#include <unistd.h>
#include <errno.h>
#include "libc.h"
#include "lock.h"
#include "pthread_impl.h"
#include "fork_impl.h"
#include "stdio_impl.h"
#include "aio_impl.h"
#include "fbx_fork.h"

static volatile int *const dummy_lockptr = 0;

#ifdef __wasilibc_unmodified_upstream
weak_alias(dummy_lockptr, __at_quick_exit_lockptr);
weak_alias(dummy_lockptr, __atexit_lockptr);
weak_alias(dummy_lockptr, __locale_lockptr);
weak_alias(dummy_lockptr, __random_lockptr);
weak_alias(dummy_lockptr, __sem_open_lockptr);
weak_alias(dummy_lockptr, __stdio_ofl_lockptr);
weak_alias(dummy_lockptr, __syslog_lockptr);
weak_alias(dummy_lockptr, __timezone_lockptr);

weak_alias(dummy_lockptr, __vmlock_lockptr);
#else
extern volatile int *const __gettext_lockptr;
extern hidden volatile int *const __services_lockptr;
weak_alias(dummy_lockptr, __services_lockptr);
weak_alias(dummy_lockptr, __dlerror_lockptr);
weak_alias(dummy_lockptr, __bump_lockptr);
#endif

static volatile int *const *const atfork_locks[] = {
	&__at_quick_exit_lockptr,
	&__atexit_lockptr,
	&__dlerror_lockptr,
	&__gettext_lockptr,
	&__locale_lockptr,
	&__random_lockptr,
	&__sem_open_lockptr,
	&__stdio_ofl_lockptr,
	&__syslog_lockptr,
	&__timezone_lockptr,
	&__bump_lockptr,
#ifndef __wasilibc_unmodified_upstream
	&__services_lockptr,
#endif
};

static void dummy(int x) { }
#ifdef __wasilibc_unmodified_upstream
weak_alias(dummy, __fork_handler);
#endif
weak_alias(dummy, __malloc_atfork);
weak_alias(dummy, __ldso_atfork);
#ifndef __wasilibc_unmodified_upstream
/* The locks below whose holders allocate, so fork takes them before malloc's.
 * aio's was taken inside _Fork, after malloc's, against a thread submitting its
 * first request on a descriptor (upstream musl moved it here for the same
 * reason); the thread-key lock was not taken at all, nor was the guest message
 * queues'. */
extern hidden void __pthread_key_atfork(int);
extern hidden void __fbx_mq_guest_atfork(int);
weak_alias(dummy, __aio_atfork);
weak_alias(dummy, __pthread_key_atfork);
weak_alias(dummy, __fbx_mq_guest_atfork);
#endif

#ifdef __wasilibc_unmodified_upstream
static void dummy_0(void) { }
weak_alias(dummy_0, __tl_lock);
weak_alias(dummy_0, __tl_unlock);
#endif

static int held_by_forker(FILE *f, pthread_t self)
{
	FILE *held;
	if (!f->lockcount) return 0;
	for (held = self->stdio_locks; held; held = held->next_locked)
		if (held == f) return 1;
	return 0;
}

/* Every FILE the forking thread holds through flockfile() is held by the child
 * too, but the lock word names the PARENT thread's tid and the child's thread
 * has a new one: stdio on that stream would block until the final unlock.
 * Needed whether or not other threads ever existed, so it does not depend on
 * libc.need_locks (which is back to -1 once the last worker has exited). */
static void repair_forker_held_locks(pthread_t self)
{
	FILE *f;
	for (f = self->stdio_locks; f; f = f->next_locked)
		f->lock = self->tid;
}

static void reown_or_unlock(FILE *f, pthread_t self)
{
	if (f->lock < 0) return;
	if (held_by_forker(f, self)) return;
	f->lock = 0;
	f->lockcount = 0;
}

/* firebox#E3X — the child must not inherit per-FILE stdio locks held by the
 * parent's OTHER threads.
 *
 * Those threads do not exist in the child, so a FILE lock word naming one of
 * them is never released: the first stdio call on that FILE blocks forever, and
 * so does exit(), because __stdio_exit takes every FILE's lock to flush it
 * (seen as intermittent pthread_exit/6-1 timeouts, firebox#N6E). glibc resets
 * the locks in the child (fresetlockfiles); this does the same.
 *
 * A FILE the forking thread itself holds through flockfile() stays held: the
 * child is a copy of that thread and continues to own it. Its lock word names
 * the parent thread's tid, and the child's thread has a new one, so the word is
 * re-pointed at the child's tid (repair_forker_held_locks, which runs even when
 * no other thread ever existed); the lockcount and the thread's stdio_locks
 * list entry are untouched, so funlockfile() keeps working. Every other FILE is
 * unlocked and its lockcount cleared; its next_locked/prev_locked links belong
 * to a dead thread's list and are never read once lockcount is 0.
 *
 * A negative lock word is FFINALLOCK's "being closed" state; those are left
 * alone, as FLOCK already skips them.
 *
 * The parent is NOT made to take every FILE's lock before _Fork: a thread
 * blocked in a read on stdin holds stdin's lock for as long as the read blocks,
 * and a fork() that waited on it would hang in the parent. Only the child is
 * touched. The cost is the one glibc has: a buffer another thread was midway
 * through writing is copied as it stood. */
static void reset_stdio_locks_in_child(pthread_t self)
{
	FILE *f;
	FILE *const std[] = { __stdin_used, __stdout_used, __stderr_used };
	int i;

	for (i = 0; i < sizeof std / sizeof *std; i++)
		if (std[i]) reown_or_unlock(std[i], self);
	/* The ofl lock itself was just reset by the atfork loop in the caller, and
	 * this is the child's only thread, so taking it cannot block. */
	for (f = *__ofl_lock(); f; f = f->next)
		reown_or_unlock(f, self);
	__ofl_unlock();
}

/* firebox#CBP — fork() is DEFINED in EH builds too.
 *
 * Upstream 0008d18 ("Disallow fork/vfork in EH configuration, since it's not
 * supported") wrapped this whole file — and _Fork.c — in
 * `!defined(__wasm_exception_handling__)`. Every EH variant compiles with
 * -fwasm-exceptions (Makefile-eh) or gets it via EXTRA_CFLAGS
 * (scripts/wasix-libc/build.sh --ehpic), and clang predefines
 * __wasm_exception_handling__ under that flag, so BOTH TUs compiled to EMPTY
 * objects and `fork` / `_fork_internal` / `_Fork` were absent from every EH
 * libc.a and from the shipped shared libc.so.
 *
 * That is an Invariant-0 hole, not a config choice. Three measured facts:
 *   1. `daemon()` (legacy/daemon.c) and `wordexp()` (misc/wordexp.c) CALL
 *      fork(). The libc group links --whole-archive, so both members are pulled
 *      in unconditionally and every wasixcc guest without its own fork() shim
 *      FAILED TO LINK (cpython died at configure: "C compiler cannot create
 *      executables").
 *   2. The shared libc.so imported `env.fork` — the moat's flagship syscall
 *      delegated back to whatever thin main happened to define it.
 *   3. firebox#FD6 already un-gated the PROTOTYPE in unistd.h on the claim that
 *      the definition shipped in every EH libc. It did not. This closes that
 *      half.
 *
 * Nothing in fork()/_Fork() is EH-sensitive: the guest side is plain C that
 * reaches the host through the `__wasi_proc_fork` import — no asyncify
 * intrinsic, no setjmp/longjmp, no unwind interaction. Whether the HOST can
 * service the fork is a runtime question the host answers at the syscall
 * boundary (wasmer returns Errno::Notsup for a dynamically-linked module or one
 * with no exported __stack_pointer, and _Fork propagates it as -1/errno — the
 * honest POSIX failure). Deleting the SYMBOL at compile time converts that
 * recoverable runtime absence into an unlinkable program, which is strictly
 * less faithful and is what broke python.
 *
 * vfork KEEPS its EH branch (vfork.c) — that one genuinely differs under EH
 * (setjmp/longjmp + proc_fork_env), and so does __clone (pthread_impl.h). */
pid_t fork(void)
{
	return _fork_internal(1);
}

#ifndef __wasilibc_unmodified_upstream
/* firebox#8PN — what the kernel does to a fork child's memory before the child
 * runs (kernel/fork.c dup_mmap): memory locks are not inherited, a
 * MADV_WIPEONFORK page starts zero-filled, a MADV_DONTFORK page is not mapped.
 * The emulated-mman object keeps that per-page state and applies it here,
 * after fork()'s locks are released (it may munmap, which may free) and before
 * the atfork child handlers run. */
extern void __wasix_mman_fork_child(void);
#endif

pid_t _fork_internal(int copy_mem)
{
	sigset_t set;
#ifdef __wasilibc_unmodified_upstream
	__fork_handler(-1);
	__block_app_sigs(&set);
#else
	/* firebox#2BB: a handler that calls fork must not run while this thread
	 * holds fork's own locks, or its nested fork waits for them forever: the
	 * atfork lock (__fork_handler, taken at -1 and held through the prepare
	 * callbacks, _Fork and the parent or child callbacks), the libc locks
	 * below and mman's. musl blocks application signals across the inner
	 * part. Here _Fork's __restore_sigs would drain them before the outer
	 * locks are released, and a mask also covering the callbacks would show
	 * them a fully blocked mask and discard the changes they make to it.
	 * The inline-delivery bracket defers delivery without touching the mask:
	 * __wasm_signal pends, every drain (_Fork's restore, mman's unlocks, a
	 * callback's own unblock) waits, and end() delivers under whatever mask
	 * the callbacks left, once every lock is released. _Fork's
	 * __restore_sigs still re-registers the child's signal callback. A
	 * blocking call inside a callback that a signal interrupts returns EINTR
	 * before that signal's handler has run. */
	__wasm_inline_delivery_begin();
	__fork_handler(-1);
#endif
	int need_locks = libc.need_locks > 0;
	if (need_locks) {
		__ldso_atfork(-1);
#ifndef __wasilibc_unmodified_upstream
		__pthread_key_atfork(-1);
		__aio_atfork(-1);
		__fbx_mq_guest_atfork(-1);
#endif
		__inhibit_ptc();
		for (int i=0; i<sizeof atfork_locks/sizeof *atfork_locks; i++)
			if (*atfork_locks[i]) LOCK(*atfork_locks[i]);
		__malloc_atfork(-1);
		__tl_lock();
	}
	pthread_t self=__pthread_self(), next=self->next;
	pid_t ret = _Fork(copy_mem);
	int errno_save = errno;
	if (!ret) repair_forker_held_locks(self);
	if (need_locks) {
		if (!ret) {
			for (pthread_t td=next; td!=self; td=td->next)
				td->tid = -1;
			if (__vmlock_lockptr) {
				__vmlock_lockptr[0] = 0;
				__vmlock_lockptr[1] = 0;
			}
		}
		__tl_unlock();
		__malloc_atfork(!ret);
		for (int i=0; i<sizeof atfork_locks/sizeof *atfork_locks; i++)
			if (*atfork_locks[i])
				if (ret) UNLOCK(*atfork_locks[i]);
				else LOCK_FORK_CHILD(*atfork_locks[i]);
		if (!ret) reset_stdio_locks_in_child(self);
		__release_ptc();
#ifndef __wasilibc_unmodified_upstream
		__fbx_mq_guest_atfork(!ret);
		if (ret) __aio_atfork(0);   /* the child's is _Fork's */
		__pthread_key_atfork(!ret);
#endif
		__ldso_atfork(!ret);
	}
#ifdef __wasilibc_unmodified_upstream
	__restore_sigs(&set);
#else
	if (!ret && copy_mem) {
		__wasix_mman_fork_child();
		errno = errno_save;
	}
#endif
	__fork_handler(!ret);
#ifndef __wasilibc_unmodified_upstream
	__wasm_inline_delivery_end();
#endif
	if (ret<0) errno = errno_save;
	return ret;
}