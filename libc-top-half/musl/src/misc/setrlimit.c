#include <sys/resource.h>
#include <errno.h>
#include <stdint.h>
#ifdef __wasilibc_unmodified_upstream
#include "syscall.h"
#endif
#include "libc.h"
#include <wasi/libc.h>
#ifndef __wasilibc_unmodified_upstream
#include <__wasilibc_mq.h>
#include <__wasilibc_rlimit.h>
#include "lock.h"
#include <signal.h>
// firebox#1GJ: __wasix_resource_set_nofile + __WASI_ERRNO_* (api.h pulls in
// api_firebox.h) — the host wire that makes RLIMIT_NOFILE actually enforced.
#include <wasi/api.h>
#endif

#ifdef __wasilibc_unmodified_upstream
#define MIN(a, b) ((a)<(b) ? (a) : (b))
#define FIX(x) do{ if ((x)>=SYSCALL_RLIM_INFINITY) (x)=RLIM_INFINITY; }while(0)

struct ctx {
	unsigned long lim[2];
	int res;
	int err;
};

static void do_setrlimit(void *p)
{
	struct ctx *c = p;
	if (c->err>0) return;
	c->err = -__syscall(SYS_setrlimit, c->res, c->lim);
}
#endif

#ifndef __wasilibc_unmodified_upstream
// firebox#KZ1: WASI has no host setrlimit syscall, so the process rlimits live
// in this table. Only RLIMIT_DATA and RLIMIT_AS are *enforced* — via the sbrk
// malloc-arena ceiling (__wasilibc_sbrk_max) — because that is the one resource
// wasix-libc controls end to end (dlmalloc is MORECORE-only, HAVE_MMAP == 0, so
// every allocation flows through sbrk). Every other resource is stored so that
// getrlimit() round-trips the value a program set, but is otherwise advisory.
// (RLIMIT_NOFILE is not in this table at all: the host fd table enforces it,
// firebox#ASY, and setrlimit/getrlimit route to it, firebox#1GJ/#48H.)
//
// The table is BSS-zeroed. A resource reports RLIM_INFINITY (its Linux default
// for an unconstrained process) until its bit is raised in `set_mask`; tracking
// "set" separately lets RLIM_INFINITY (all-ones, so != 0) stay the default with
// no runtime initializer and no GNU range-designated static init. RLIM_NLIMITS
// is 16, so a plain `unsigned` mask is wide enough.
//
// One lock covers the table, set mask, hard-limit checks and memory ceilings.
//
// The lock is not on fork.c's lock list, so a fork child can inherit it held by
// a thread it does not have -- and _Fork itself reads RLIMIT_NPROC from this
// table, so such a child could not even fork again. A process with exactly one
// thread cannot have the lock legitimately held when it enters here (the lock
// is not recursive and nothing blocks while holding it), so a held lock seen
// with one thread is that inherited one, and is cleared before it is taken.
//
// Why not the lock list, or pthread_atfork handlers: the shared libc exports
// every symbol it defines and imports a function table sized by the addresses
// it takes, so a named lock pointer or a handler is a new provider generation.
// Both were tried (36280117, bd8256e0) and both minted one.
// Application signals are blocked from before the lock until after it: the
// holder calls the host and loops, both places a handler can start, and one
// that calls setrlimit(), getrlimit() or fork() (which reads RLIMIT_NPROC)
// would wait for the thread it interrupted.
#ifdef _REENTRANT
static volatile int rlimit_lock[1];
#endif

static void rlimit_acquire(sigset_t *old, int *saved)
{
	sigset_t app;
	sigfillset(&app);
	*saved = pthread_sigmask(SIG_BLOCK, &app, old) == 0;
#ifdef _REENTRANT
	if (!libc.threads_minus_1) rlimit_lock[0] = 0;
#endif
	LOCK(rlimit_lock);
}

static void rlimit_release(const sigset_t *old, int saved)
{
	UNLOCK(rlimit_lock);
	if (saved) pthread_sigmask(SIG_SETMASK, old, 0);
}

static struct rlimit rlimits[RLIM_NLIMITS];
static unsigned rlimit_set_mask;

// firebox#J13: a vfork child's rlimits are the CHILD's. Linux copies them into
// the child (vfork shares memory, not the rlimits), but here they live in this
// table, which a vfork child shares, so a child's setrlimit() before exec used
// to become the parent's (MEASURED, both families). The fix is copy-on-write,
// keyed on the thread, as for the signal dispositions (signal/sigaction.c,
// __fbx_sig_undo): process/vfork.c hands this file a zeroed record before the
// host is asked, and the child, which runs on the same thread, puts it in
// force as its first act; the child's first change to a resource saves the
// parent's value, and the parent's resume puts
// back exactly the resources the child changed. Another thread of the parent
// has no record, so its setrlimit() during the window stays the parent's.
// (NOFILE and MSGQUEUE are host state, kept per process by the host, and
// never pass through here.)
struct rlimit_vfork_undo {
	unsigned dirty;
	unsigned set_mask;
	struct rlimit lim[RLIM_NLIMITS];
	// The bracket this one was opened inside: a vfork child that vforks.
	struct rlimit_vfork_undo *outer;
};
static __FBX_THREAD_LOCAL struct rlimit_vfork_undo *rlimit_undo;

// The sbrk ceiling in effect before any rlimit was applied — normally
// UINTPTR_MAX, but an embedder (blink's wasm64 linear-mapping mode,
// firebox#796/#853) may have lowered __wasilibc_sbrk_max first. Captured once,
// on the first RLIMIT_DATA/RLIMIT_AS store, so that re-raising a memory rlimit
// to RLIM_INFINITY restores the embedder's ceiling instead of clobbering it to
// "unlimited".
static uintptr_t sbrk_ceiling_base;
static int sbrk_ceiling_base_captured;

// wasm-ld synthesizes &__heap_base at the start of the heap region; sbrk()
// starts its break there and grows up (see sbrk.c).
extern unsigned char __heap_base;

// RLIMIT_AS caps the *total* virtual address space. In the single-linear-memory
// wasm model the heap high-water (sbrk's break) is the top of used memory, so
// the limit is an absolute ceiling on the break. A limit at or above the
// addressable range imposes no ceiling.
static uintptr_t as_limit_to_ceiling(rlim_t lim) {
	if (lim >= (rlim_t)UINTPTR_MAX)
		return UINTPTR_MAX;
	return (uintptr_t)lim;
}

// RLIMIT_DATA caps the data segment — here the heap that sbrk manages. The heap
// begins at &__heap_base, so the break may advance rlim_cur bytes from there:
// ceiling = __heap_base + rlim_cur. (Static data below __heap_base is not
// counted — a small, more-permissive divergence from Linux that does not affect
// the ENOMEM-at-the-limit semantics this limit exists to provide.)
static uintptr_t data_limit_to_ceiling(rlim_t lim) {
	uintptr_t base = (uintptr_t)&__heap_base;
	if (lim >= (rlim_t)UINTPTR_MAX)
		return UINTPTR_MAX;
	uintptr_t l = (uintptr_t)lim;
	if (l > UINTPTR_MAX - base) // would overflow past the addressable range
		return UINTPTR_MAX;
	return base + l;
}

// Recompute __wasilibc_sbrk_max as the tightest of the embedder/default base
// and whichever of RLIMIT_DATA / RLIMIT_AS are set. Called after a store to
// either of those two resources.
static void apply_memory_rlimits(void) {
	if (!sbrk_ceiling_base_captured) {
		sbrk_ceiling_base = __atomic_load_n(&__wasilibc_sbrk_max, __ATOMIC_RELAXED);
		sbrk_ceiling_base_captured = 1;
	}
	uintptr_t ceiling = sbrk_ceiling_base;
	if (rlimit_set_mask & (1u << RLIMIT_DATA)) {
		uintptr_t c = data_limit_to_ceiling(rlimits[RLIMIT_DATA].rlim_cur);
		if (c < ceiling) ceiling = c;
	}
	if (rlimit_set_mask & (1u << RLIMIT_AS)) {
		uintptr_t c = as_limit_to_ceiling(rlimits[RLIMIT_AS].rlim_cur);
		if (c < ceiling) ceiling = c;
	}
	__atomic_store_n(&__wasilibc_sbrk_max, ceiling, __ATOMIC_RELAXED);
}

static void get_stored_rlimit_locked(int resource, struct rlimit *rlim) {
	if (rlimit_set_mask & (1u << resource)) {
		*rlim = rlimits[resource];
	} else if (resource == RLIMIT_NICE) {
		/* The unprivileged scheduler starts without a nice allowance. */
		*rlim = (struct rlimit){0, 0};
	} else {
		rlim->rlim_cur = RLIM_INFINITY;
		rlim->rlim_max = RLIM_INFINITY;
	}
}

void __wasilibc_get_stored_rlimit(int resource, struct rlimit *rlim) {
	sigset_t old;
	int saved;
	rlimit_acquire(&old, &saved);
	get_stored_rlimit_locked(resource, rlim);
	rlimit_release(&old, saved);
}

static int setrlimit_locked(int resource, const struct rlimit *rlim) {
	if (resource < 0 || resource >= RLIM_NLIMITS) {
		errno = EINVAL;
		return -1;
	}
	// POSIX: the soft limit may not exceed the hard limit.
	if (rlim->rlim_cur > rlim->rlim_max) {
		errno = EINVAL;
		return -1;
	}
	// firebox#1GJ/#48H: RLIMIT_NOFILE lives on the host fd table, which both
	// ENFORCES it (a newly allocated fd *number* >= the soft limit fails with
	// EMFILE) and REPORTS it (getrlimit reads it back through
	// __wasix_resource_get_nofile). The host applies Linux's unprivileged rules
	// itself — EINVAL for soft > hard, EPERM for a hard-limit raise past its
	// finite default (4096) — so NOFILE goes straight there and is never
	// recorded in this table: one source of truth, so what getrlimit reports is
	// what open() enforces. Other resources keep their table-only behavior
	// (RLIMIT_DATA/RLIMIT_AS drive the sbrk ceiling).
	if (resource == RLIMIT_NOFILE) {
		__wasi_errno_t e = __wasix_resource_set_nofile(rlim->rlim_cur, rlim->rlim_max);
		if (e != __WASI_ERRNO_SUCCESS) {
			errno = __wasilibc_errno_from_wasi((int)e);
			return -1;
		}
		return 0;
	}
#ifdef __linux__ // firebox#QM6 is linux-family only: legacy frozen (#B16 RET, firebox#9VQ)
	// firebox#QM6: RLIMIT_STACK goes to the host, which applies Linux's
	// unprivileged rules itself (EINVAL for soft > hard, EPERM for a hard
	// raise), sizes the next image's main stack from it at exec, and on the
	// main thread moves the stack guard to the new soft limit. Kept per
	// process by the host, so a vfork child's limit is its own (#J13).
	if (resource == RLIMIT_STACK) {
		int32_t e = __wasilibc_resource_set_stack((int64_t)rlim->rlim_cur,
		                                          (int64_t)rlim->rlim_max);
		if (e != __WASI_ERRNO_SUCCESS) {
			errno = __wasilibc_errno_from_wasi(e);
			return -1;
		}
		return 0;
	}
#endif
	if (resource == RLIMIT_MSGQUEUE && __wasilibc_mq_host_supported()) {
		uint64_t lim[2] = { rlim->rlim_cur, rlim->rlim_max };
		int32_t e = __wasilibc_mq_rlimit(lim, 0);
		if (e != __WASI_ERRNO_SUCCESS) {
			errno = __wasilibc_errno_from_wasi(e);
			return -1;
		}
		return 0;
	}
	// Unprivileged processes may lower the hard limit but never raise it; the
	// sandbox grants no CAP_SYS_RESOURCE. The default hard limit is
	// RLIM_INFINITY, so the first setrlimit for a resource always succeeds.
	struct rlimit cur;
	get_stored_rlimit_locked(resource, &cur);
	if (rlim->rlim_max > cur.rlim_max) {
		errno = EPERM;
		return -1;
	}
	struct rlimit_vfork_undo *undo = rlimit_undo;
	if (undo && !(undo->dirty & (1u << resource))) {
		undo->dirty |= 1u << resource;
		undo->set_mask |= rlimit_set_mask & (1u << resource);
		undo->lim[resource] = rlimits[resource];
	}
	rlimits[resource] = *rlim;
	rlimit_set_mask |= (1u << resource);
	if (resource == RLIMIT_DATA || resource == RLIMIT_AS)
		apply_memory_rlimits();
	return 0;
}

// firebox#J13: the vfork bracket (see rlimit_undo above). vfork.c owns the
// record's storage: it asks the size, calls prepare() in the parent with the
// zeroed block, the child calls enter() first (a store: firebox#3TX, see
// process/vfork.c), and on the parent's resume end() restores the parent's
// limits; vfork.c then frees the block.
hidden size_t __fbx_rlimit_vfork_size(void)
{
	return sizeof(struct rlimit_vfork_undo);
}

hidden void __fbx_rlimit_vfork_prepare(void *block)
{
	struct rlimit_vfork_undo *undo = block;
	undo->outer = rlimit_undo;
}

hidden void __fbx_rlimit_vfork_enter(void *block)
{
	rlimit_undo = block;
}

hidden void __fbx_rlimit_vfork_end(void *block)
{
	struct rlimit_vfork_undo *undo = rlimit_undo;
	/* Only the closing vfork's own record (process/vfork.c). */
	if (!undo || undo != block) return;
	rlimit_undo = 0;
	sigset_t old;
	int saved;
	rlimit_acquire(&old, &saved);
	for (int r = 0; r < RLIM_NLIMITS; r++) {
		if (!(undo->dirty & (1u << r))) continue;
		rlimits[r] = undo->lim[r];
		rlimit_set_mask = (rlimit_set_mask & ~(1u << r)) | (undo->set_mask & (1u << r));
	}
	if (undo->dirty & ((1u << RLIMIT_DATA) | (1u << RLIMIT_AS)))
		apply_memory_rlimits();
	rlimit_release(&old, saved);
	// A vfork child's own bracket closing: its parent's is open again.
	rlimit_undo = undo->outer;
}
#endif

int setrlimit(int resource, const struct rlimit *rlim)
{
#ifdef __wasilibc_unmodified_upstream
	struct rlimit tmp;
	if (SYSCALL_RLIM_INFINITY != RLIM_INFINITY) {
		tmp = *rlim;
		FIX(tmp.rlim_cur);
		FIX(tmp.rlim_max);
		rlim = &tmp;
	}
	int ret = __syscall(SYS_prlimit64, 0, resource, rlim, 0);
	if (ret != -ENOSYS) return __syscall_ret(ret);

	struct ctx c = {
		.lim[0] = MIN(rlim->rlim_cur, MIN(-1UL, SYSCALL_RLIM_INFINITY)),
		.lim[1] = MIN(rlim->rlim_max, MIN(-1UL, SYSCALL_RLIM_INFINITY)),
		.res = resource, .err = -1
	};
	__synccall(do_setrlimit, &c);
	if (c.err) {
		if (c.err>0) errno = c.err;
		return -1;
	}
	return 0;
#else
	sigset_t old;
	int saved;
	rlimit_acquire(&old, &saved);
	int ret = setrlimit_locked(resource, rlim);
	rlimit_release(&old, saved);
	return ret;
#endif
}

weak_alias(setrlimit, setrlimit64);
