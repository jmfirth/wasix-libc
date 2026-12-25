#include <unistd.h>
#include <signal.h>
#include "syscall.h"
#ifdef __wasilibc_unmodified_upstream
#else
#include <wasi/api.h>
#include <wasi/libc.h>
#include <errno.h>
#include <sys/resource.h>
#include <__wasilibc_rlimit.h>
#endif
#include "libc.h"
#include "lock.h"
#include "pthread_impl.h"
#include "aio_impl.h"
#include "fbx_fork.h"
#include "fbx_host_note.h"

/* Upstream 1.2.6 split the part after the system call off as __post_Fork,
 * for its clone(). Ours (musl-linux/src/linux/clone.c) calls fork() instead,
 * so it stays in one piece here. What 1.2.3 to 1.2.6 changed in it holds
 * here too: aio's lock is fork()'s, and a child frees the thread list lock
 * itself (it has no kernel to do it at a thread's exit). */

/* firebox#CBP — _Fork() is DEFINED in EH builds too; see the rationale header
 * in fork.c. Upstream 0008d18 hid this TU behind
 * `!defined(__wasm_exception_handling__)`, which erased `_Fork` and
 * `__aio_atfork` from every EH libc. The only host contact below is the
 * `__wasi_proc_fork` import — nothing here interacts with the EH/unwind model,
 * and a host that cannot fork answers Errno::Notsup, which this function
 * propagates as -1/errno (the faithful POSIX failure) rather than the program
 * failing to link. */

static void dummy(int x) { }
weak_alias(dummy, __aio_atfork);
#ifdef __linux__
extern hidden volatile int __exit_lock[1];
#endif

#ifndef __wasilibc_unmodified_upstream
/* firebox#VYD — clear the child's queued/pending signal state (defined in
 * signal/sigaction.c). POSIX fork(2): the child's set of pending signals is
 * empty. The child inherits a COPY of the parent's linear memory, so without
 * this its __fbx_rtsigq RT ring keeps the parent's queued records — and since
 * regression/raise-race's handler1 fork()s from INSIDE the ring-drain loop, a
 * child with a non-empty ring would re-enter that loop and fork grandchildren
 * unboundedly. Clearing here makes the child's drain re-check see an empty ring
 * and exit. */
extern void __fbx_clear_pending_on_fork(void);

/* #2BB: these must resolve to the owner of mmap's registry. A provider
 * links mman itself. Only a static link may use mman_fork_stubs.o. */
extern int __wasix_mman_fork_lock(void);
extern void __wasix_mman_fork_unlock(void);

/* firebox#5DN: the locks an async-signal-safe call takes, which a child of
 * either fork() or _Fork() may therefore make, in a process that had other
 * threads: a pathname's (the cwd mirror and the preopen table), the
 * shared-memory inode set, the rlimit table (fork() itself reads it) and the
 * signal actions, which every handler's dispatch reads too. A child that
 * copied one held by a thread it does not have waited for it forever. They are
 * held across the copy, so the data is whole as well as the lock free.
 *
 * Each is a leaf: its holder takes no other lock, allocates nothing, and has
 * the application signals blocked, so no handler can fork inside it. That is
 * what lets them be taken here, after malloc's lock, in any order. A lock
 * whose holder allocates belongs in fork(), before malloc's. */
extern hidden volatile int *const __wasilibc_cwd_lockptr;
extern hidden volatile int *const __wasilibc_preopen_lockptr;
extern hidden volatile int *const __shm_inode_lockptr;
extern hidden volatile int *const __rlimit_lockptr;
extern hidden volatile int *const __eintr_handler_lockptr;
static volatile int *const dummy_lockptr = 0;
weak_alias(dummy_lockptr, __wasilibc_cwd_lockptr);
weak_alias(dummy_lockptr, __wasilibc_preopen_lockptr);
weak_alias(dummy_lockptr, __shm_inode_lockptr);
static volatile int *const *const copy_locks[] = {
	&__wasilibc_cwd_lockptr,
	&__wasilibc_preopen_lockptr,
	&__shm_inode_lockptr,
	&__rlimit_lockptr,
	&__eintr_handler_lockptr,
};
#define N_COPY_LOCKS (sizeof copy_locks / sizeof *copy_locks)

/* A vfork's parent, resumed, with every signal blocked: a child killed while it
 * held one of these never released it, and the parent, on the same thread,
 * would wait for itself in the rest of the close. What a child left half done
 * under them the close puts back (the undo records, the cwd mirror) or is whole
 * at every store (the preopens and shm inodes). malloc's and stdio's locks are
 * not freed: their data is not whole, and Linux leaves them held as well.
 *
 * This does not cover every kill. The host stops a killed process at any
 * instruction, and between the store that takes a lock and the one that records
 * the holder (__lock.c) nothing says whose it is. Nor does it cover the locks of
 * state Linux keeps in the kernel that are not listed here: mman.c's four, the
 * guest message queues' and the timers' (firebox#HFX). */
hidden void __fbx_vfork_child_unlock(void)
{
#ifdef _REENTRANT
	for (int i = 0; i < N_COPY_LOCKS; i++)
		if (*copy_locks[i]) __firebox_lock_sweep_wake_one(*copy_locks[i]);
#endif
}

/* time/timer_create.c: the child has no timers and no manager thread. */
extern hidden void __fbx_timer_fork_child(void);
static void dummy_child(void) { }
weak_alias(dummy_child, __fbx_timer_fork_child);

// firebox#AB2 — RLIMIT_NPROC fork admission control.
//
// Linux fails fork()/clone() with EAGAIN in copy_process when the calling
// user's live process count already meets or exceeds RLIMIT_NPROC (the soft
// limit). WASI exposes no host process-count authority the guest can
// consult, but the calling process ITSELF always counts as at least one
// process against that per-user limit — so whenever the soft limit is <= 1
// the count is already met with certainty and fork MUST fail EAGAIN. That
// reproduces Linux exactly for RLIMIT_NPROC 0 and 1 (the cases decidable in
// the guest) with zero risk of a false denial; the default limit is
// RLIM_INFINITY, so an unconstrained process is never touched. Soft limits
// >= 2 need a global live-process count only the host control plane tracks
// and are left unenforced here (documented in work/tasks/AB2). fork() asks
// in _Fork below and the legacy non-EH vfork() asks in process/vfork.c, so
// both honor the limit. On fork's failure path the atfork PARENT handlers
// still run — _fork_internal calls __fork_handler(!ret)==__fork_handler(0)
// for ret<0, the parent phase — and the EAGAIN errno survives their clobber
// via _fork_internal's errno_save/restore. That errno-across-a-failed-fork
// contract is exactly what regression/pthread_atfork-errno-clobber pins.
hidden int __fbx_fork_nproc_refused(void)
{
	struct rlimit rl;
	__wasilibc_get_stored_rlimit(RLIMIT_NPROC, &rl);
	return rl.rlim_cur != RLIM_INFINITY && rl.rlim_cur <= 1;
}
#endif

pid_t _Fork(int copy_mem)
{
	pid_t ret;
	sigset_t set;
#ifndef __wasilibc_unmodified_upstream
	if (__fbx_fork_nproc_refused()) {
		errno = EAGAIN;
		return -1;
	}
#endif
	__block_all_sigs(&set);
	LOCK(__abort_lock);
#ifdef __wasilibc_unmodified_upstream
#ifdef SYS_fork
	ret = __syscall(SYS_fork);
#else
	ret = __syscall(SYS_clone, SIGCHLD, 0);
#endif
#else
	__wasi_pid_t pid = -1;
	int err;
	/* firebox#6RT: a child that would get a private copy of memory the process
	 * maps MAP_SHARED (anonymous or file-backed) is refused with
	 * ENOMEM, the browser's answer for a writable file copy it cannot share.
	 * Only a memory-copying fork splits memory. mman's locks are held from the
	 * check through proc_fork, so the answer cannot go stale and the child does
	 * not inherit one held by a thread it lacks. They are taken last, after
	 * every libc lock fork() and this function hold: no mman lock holder takes
	 * a libc lock, so the order cannot invert (the rule is at mman.c's
	 * g_window_op_lock). */
	const int copy_locked = copy_mem;
	if (copy_locked)
		for (int i = 0; i < N_COPY_LOCKS; i++)
			if (*copy_locks[i]) LOCK(*copy_locks[i]);
	if (copy_locked && __wasix_mman_fork_lock())
		err = __WASI_ERRNO_NOMEM;
	else {
		/* firebox#WP1: every signal is blocked here, so the host couldn't tell
		 * one the program blocks, which stays the parent's. */
		struct __fbx_host_note note;
		__fbx_note_mask(&note, &set);
		err = __wasi_proc_fork(copy_mem, &pid);
		__fbx_note_done(&note);
	}
	if (copy_locked) {
		__wasix_mman_fork_unlock();
		for (int i = N_COPY_LOCKS; i-- > 0; )
			if (*copy_locks[i]) {
				if (err == 0 && pid == 0) LOCK_FORK_CHILD(*copy_locks[i]);
				else UNLOCK(*copy_locks[i]);
			}
	}
	if (err != 0) {
		/* firebox#87F/#XBX — TRANSLATE the WASI errno into the guest's own
		 * numbering before it becomes `errno`. `__wasi_proc_fork` returns a
		 * `__wasi_errno_t`; `__syscall_ret` stores whatever it is handed
		 * verbatim. Handing it the raw WASI number published a value that is
		 * NOT AN ERRNO in this guest: the host's refusal of fork() on a
		 * non-snapshottable module is `Errno::Notsup` = WASI 58, and this
		 * libc's errno space is Linux-numbered (`ENOTSUP` is 95; 58 is not
		 * defined at all, MEASURED in arch/generic/bits/errno.h). musl's
		 * `strerror` has no row for 58, so it fell through to the index-0
		 * row and EVERY refused fork() reported
		 *
		 *     fork() returned -1, and perror said "Success"
		 *
		 * on BOTH link postures — the static atom and the Route C / PIC thin
		 * main alike. That is the fail-open invariant 3 admits no deferral
		 * for: broken state indistinguishable from working state, reachable
		 * by any portable program that branches on `errno`. GNU tar's
		 * `xfork`/`call_arg_fatal` prints it as
		 * `child process: Cannot fork: Success`.
		 *
		 * It also defeated every value test a caller could write:
		 * `errno == ENOTSUP`, `== EAGAIN` and `== ENOSYS` were all false, so
		 * a retry loop and a graceful-degradation branch were equally dead.
		 *
		 * This is the same carrier class #XBX fixed in `epoll_ctl`
		 * (src/linux/epoll.c), and `vfork.c`'s `__vfork_internal` already
		 * translates its `__wasi_proc_fork_env` result the same way — _Fork
		 * was the surviving raw-propagation site in the fork family, and the
		 * only `ret = -err` in musl's tree. The rule it broke is stated at
		 * `libc-bottom-half/headers/public/__errno_values.h`: runtime callers
		 * use `__wasilibc_errno_from_wasi()`, and an unmapped guest number is
		 * indistinguishable from a real errno at the call site.
		 *
		 * NOT decorative and NOT identity: the map sends
		 * `__WASI_ERRNO_NOTSUP` (58) to `ENOTSUP` (95).
		 *
		 * The RLIMIT_NPROC admission arm above needs no such care — it sets
		 * `errno = EAGAIN` directly, already in the guest's numbering. */
		ret = -__wasilibc_errno_from_wasi((__wasi_errno_t)err);
	} else {
		ret = (int)pid;
	}
#endif
	if (!ret) {
		pthread_t self = __pthread_self();
#ifndef __wasilibc_unmodified_upstream
		/* firebox#VYD — POSIX: the child starts with an EMPTY pending-signal
		 * set. Clear the inherited __fbx_rtsigq ring + pending bitmasks so a
		 * child forked from inside an RT signal handler's ring-drain does not
		 * re-deliver the parent's queued instances (regression/raise-race). */
		__fbx_clear_pending_on_fork();
#endif
#ifdef __wasilibc_unmodified_upstream
		self->tid = __syscall(SYS_set_tid_address, &__thread_list_lock);
#else
		int r = __wasi_thread_id(&self->tid);
		if (r != 0) {
			/* Beyond this point should be unreachable. */
			a_crash();
			raise(SIGKILL);
			_Exit(127);
		}
#endif
		self->robust_list.off = 0;
		self->robust_list.pending = 0;
#ifndef __wasilibc_unmodified_upstream
		/* Another thread's pthread_setschedparam() of this one may have
		 * held it; the child's own pthread_exit takes it. */
		self->killlock[0] = 0;
#endif
#ifdef __linux__
		/* fork() in an atexit handler: exit() (exit.c) holds this in the
		 * parent. A child that then had a thread waited for it forever. */
		if (copy_mem) __exit_lock[0] = 0;
#endif
		self->next = self->prev = self;
		__thread_list_lock = 0;
		libc.threads_minus_1 = 0;
		if (libc.need_locks) libc.need_locks = -1;
		LOCK_FORK_CHILD(__abort_lock);
		__aio_atfork(1);
#ifndef __wasilibc_unmodified_upstream
		__fbx_timer_fork_child();
#endif
	} else {
		UNLOCK(__abort_lock);
	}
	__restore_sigs(&set);
	return __syscall_ret(ret);
}

#ifdef __linux__
#undef _Fork
/* Linux's _Fork: fork without running atfork handlers, the child a full copy. */
pid_t _Fork(void)
{
	return __fbx_Fork(1);
}
#endif
