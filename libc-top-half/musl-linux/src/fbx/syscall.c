/*
 * firebox#B16 L5f: syscall(), the linux family's indirect system call.
 *
 * A program (Rust std, libc++, anything written for Linux) calls
 * syscall(SYS_x, ...) with riscv's numbers, which F froze in <bits/syscall.h>.
 * There is no kernel underneath to trap into, so each number this function
 * implements is decoded and handed to the libc function that IS its
 * implementation, and that function sets errno as the kernel's return would.
 *
 * DECODING. Under the WebAssembly C ABI each variadic argument is stored at
 * its own size, so the callee must read exactly the types the caller wrote.
 * Those types are the kernel prototype's, recorded per number in
 * fbx_variadic.h (FBX_VA_SYSCALL), and for SYS_futex per operation
 * (FBX_VA_FUTEX). Both tables are expanded here into case labels, so a number
 * or operation with no row cannot be decoded by accident.
 *
 * A NUMBER WITH NO ROW fails -1/ENOSYS and reads nothing: what Linux answers
 * for a number it does not have, and never a false success. Adding a number
 * means adding its row to fbx_variadic.h and its case below.
 *
 * firebox#B67: EVERY NUMBER WHOSE CALL THIS LIBC HAS IS ANSWERED. A number
 * refused here while its libc function exists declares a capability absent
 * that is present (libuv closes every fd with syscall(SYS_close), to dodge
 * glibc's cancellation point, and edgejs could not close a file). So each
 * number is either handed to the libc function that implements it, with the
 * kernel's own conventions restored where the libc function's differ (the
 * kernel's getcwd returns a length, getpriority 20 - nice, sched_getaffinity
 * a byte count, posix_fadvise and clock_nanosleep an errno; the kernel's
 * sigset_t is 8 bytes, its struct sigaction is not libc's, and riscv32's
 * itimerval and rusage carry 32-bit time), or it has no row and fails ENOSYS.
 * The numbers without a row are those with no call in this libc (io_uring,
 * bpf, the pidfd and mount-API families, keyctl, NUMA policy, ...), and the
 * few whose raw form cannot be served faithfully; each of those is named at
 * the end of this file with the reason.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <limits.h>
#include <stdarg.h>
#include <stdint.h>
#include <time.h>
#include <unistd.h>
#include <sys/random.h>
#include <sys/sendfile.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <linux/futex.h>
#include <wasi/api.h>
#include <wasi/libc.h>
#include <dirent.h>
#include <fcntl.h>
#include <poll.h>
#include <sched.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/epoll.h>
#include <sys/eventfd.h>
#include <sys/file.h>
#include <sys/fsuid.h>
#include <sys/inotify.h>
#include <sys/ioctl.h>
#include <sys/klog.h>
#include <sys/membarrier.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include <sys/msg.h>
#include <sys/personality.h>
#include <sys/prctl.h>
#include <sys/ptrace.h>
#include <sys/quota.h>
#include <sys/reboot.h>
#include <sys/resource.h>
#include <sys/select.h>
#include <sys/sem.h>
#include <sys/shm.h>
#include <sys/signalfd.h>
#include <sys/socket.h>
#include <sys/statfs.h>
#include <sys/swap.h>
#include <sys/sysinfo.h>
#include <sys/time.h>
#include <sys/timerfd.h>
#include <sys/times.h>
#include <sys/timex.h>
#include <sys/uio.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <sys/xattr.h>
#include "libc.h"
#include "pthread_impl.h"
#include "fbx_variadic.h"

/* One decoded argument. The member read is the one the row's kind wrote. */
union fbx_arg {
	int i;
	long l;
	void *p;
};

/* The readers, one per argument kind of fbx_variadic.h. AGG has no reader:
 * no syscall() row passes an aggregate, and a row that did would fail to
 * compile here instead of being misread. */
#define FBX_RD_NONE(ap, v) ((void)0)
#define FBX_RD_I32(ap, v)  ((v).i = va_arg(ap, int))
#define FBX_RD_LONG(ap, v) ((v).l = va_arg(ap, long))
#define FBX_RD_PTR(ap, v)  ((v).p = va_arg(ap, void *))
#define FBX_RD_WORD(ap, v) ((v).i = (int)(unsigned)va_arg(ap, unsigned long))

static long fail(int e)
{
	errno = e;
	return -1;
}

/* The longest a single host wait can be asked for, in nanoseconds. A
 * timespec beyond it (tv_sec up to 2^63) saturates instead of wrapping: that
 * is still a wait no program outlives. */
static uint64_t ts_to_ns(time_t sec, long nsec)
{
	if ((uint64_t)sec >= UINT64_MAX / 1000000000u) return UINT64_MAX;
	return (uint64_t)sec * 1000000000u + (uint64_t)nsec;
}

/* FUTEX_WAIT and FUTEX_WAIT_BITSET. `ts` is relative for FUTEX_WAIT and an
 * absolute time on `clk` for FUTEX_WAIT_BITSET, as Linux defines them.
 *
 * The host wait is relative (an Option<timestamp> of nanoseconds), so an
 * absolute deadline becomes the time left on its own clock, and one already
 * past becomes 0: the host then times out at once, which is Linux's ETIMEDOUT
 * for an expired deadline.
 *
 * The host reports a word that no longer holds `val` as woken, so the EAGAIN
 * check is made here, first, as the kernel makes it before it queues. A word
 * that changes between this check and the host's own read is reported as a
 * wake (0); futex(2) permits a 0 that is spurious, and callers recheck.
 *
 * The bitset of a FUTEX_WAIT_BITSET waiter is not passed down. The only wake
 * this provider implements is FUTEX_WAKE, whose bitset is
 * FUTEX_BITSET_MATCH_ANY, and that wakes a waiter whatever its bitset, on
 * Linux too. */
static long futex_wait(uint32_t *uaddr, uint32_t val, const struct timespec *ts,
                       int absolute, clockid_t clk)
{
	/* Linux never maps page 0, so a wait on NULL faults there. Address 0 is
	 * ordinary linear memory in wasm; refuse it as the kernel would. */
	if (!uaddr) return fail(EFAULT);
	if ((uintptr_t)uaddr % sizeof(uint32_t)) return fail(EINVAL);

	__wasi_option_timestamp_t timeout = { .tag = __WASI_OPTION_NONE };
	if (ts) {
		uint64_t ns;
		if (absolute) {
			struct timespec now;
			if (clock_gettime(clk, &now)) return -1;
			if (ts->tv_sec < now.tv_sec
			    || (ts->tv_sec == now.tv_sec && ts->tv_nsec <= now.tv_nsec))
				ns = 0;
			else if (ts->tv_nsec >= now.tv_nsec)
				ns = ts_to_ns(ts->tv_sec - now.tv_sec, ts->tv_nsec - now.tv_nsec);
			else
				ns = ts_to_ns(ts->tv_sec - now.tv_sec - 1,
				              ts->tv_nsec + 1000000000L - now.tv_nsec);
		} else {
			ns = ts_to_ns(ts->tv_sec, ts->tv_nsec);
		}
		timeout.tag = __WASI_OPTION_SOME;
		timeout.u.some = ns;
	}

	if (__atomic_load_n(uaddr, __ATOMIC_SEQ_CST) != val) return fail(EAGAIN);

	__wasi_bool_t woken = __WASI_BOOL_FALSE;
	__wasi_errno_t e = __wasi_futex_wait(uaddr, val, &timeout, &woken);
	if (e) return fail(__wasilibc_errno_from_wasi(e));
	if (woken == __WASI_BOOL_FALSE) return fail(ETIMEDOUT);
	return 0;
}

/* FUTEX_WAKE: wake up to `n` waiters and return how many were woken. The host
 * wakes one waiter per call and says whether there was one, so the count is
 * exact: Rust std's futex_wake() and RwLock read it as "a thread was woken".
 *
 * `n` is an int in the kernel, and its loop wakes before it compares
 * (`if (++ret >= nr_wake) break`), so n <= 0 still wakes one waiter.
 *
 * The host's futex_wake_all would be one call instead of n + 1, but it
 * returns only whether it woke anyone, not how many. A waiter that is woken
 * and re-waits before this loop ends can be woken twice by one call, where
 * the kernel walks a locked queue once; that is a spurious wake for it, which
 * futex(2) allows, and an over-count only for a wake of more than one. */
static long futex_wake(uint32_t *uaddr, int n)
{
	if ((uintptr_t)uaddr % sizeof(uint32_t)) return fail(EINVAL);
	if (n < 1) n = 1;
	long woke = 0;
	while (woke < n) {
		__wasi_bool_t hit = __WASI_BOOL_FALSE;
		__wasi_errno_t e = __wasi_futex_wake(uaddr, &hit);
		if (e) {
			if (woke) break;
			return fail(__wasilibc_errno_from_wasi(e));
		}
		if (hit == __WASI_BOOL_FALSE) break;
		woke++;
	}
	return woke;
}

/* SYS_futex(uint32_t *uaddr, int op, ...): the rest by operation.
 *
 * Implemented: FUTEX_WAIT (relative timeout), FUTEX_WAIT_BITSET (absolute
 * timeout, CLOCK_MONOTONIC or with FUTEX_CLOCK_REALTIME), and FUTEX_WAKE,
 * each with or without FUTEX_PRIVATE_FLAG. The private flag changes nothing
 * here: a process is one wasm instance, and the host keys a futex on its
 * address in that instance.
 *
 * Every other operation fails ENOSYS, the kernel's answer for an operation it
 * lacks, as it is for one with no row. The checks run in the kernel's order:
 * sys_futex validates the timeout before do_futex refuses
 * FUTEX_CLOCK_REALTIME on an operation that does not take it. */
static long sys_futex(uint32_t *uaddr, int op, va_list ap)
{
	union fbx_arg v[4] = {{0}};
	int cmd = op & FUTEX_CMD_MASK;

	switch (cmd) {
#define X(c, k3, k4, k5, k6) \
	case c: FBX_RD_##k3(ap, v[0]); FBX_RD_##k4(ap, v[1]); \
	        FBX_RD_##k5(ap, v[2]); FBX_RD_##k6(ap, v[3]); break;
	FBX_VA_FUTEX(X)
#undef X
	default:
		return fail(ENOSYS);
	}

	const struct timespec *ts = 0;
	if (cmd == FUTEX_WAIT || cmd == FUTEX_WAIT_BITSET) {
		ts = v[1].p;
		if (ts && (ts->tv_sec < 0 || ts->tv_nsec < 0 || ts->tv_nsec >= 1000000000L))
			return fail(EINVAL);
	}

	if ((op & FUTEX_CLOCK_REALTIME) && cmd != FUTEX_WAIT_BITSET
	    && cmd != FUTEX_WAIT_REQUEUE_PI && cmd != FUTEX_LOCK_PI2)
		return fail(ENOSYS);

	switch (cmd) {
	case FUTEX_WAIT:
		return futex_wait(uaddr, (uint32_t)v[0].i, ts, 0, CLOCK_MONOTONIC);
	case FUTEX_WAIT_BITSET:
		if (!(uint32_t)v[3].i) return fail(EINVAL);
		return futex_wait(uaddr, (uint32_t)v[0].i, ts, 1,
		                  (op & FUTEX_CLOCK_REALTIME) ? CLOCK_REALTIME : CLOCK_MONOTONIC);
	case FUTEX_WAKE:
		return futex_wake(uaddr, v[0].i);
	default:
		return fail(ENOSYS);
	}
}

/* ---- firebox#B67: the kernel conventions the libc functions do not share ---- */

/* A loff_t argument: on wasm64 one LONG; on wasm32 two, lo at x and hi at
 * x + 1 (fbx_variadic.h). */
#define FBX_OFF(a, x) ((off_t)(a)[x].l)
#define FBX_LL(a, x) ((off_t)((uint64_t)(unsigned long)(a)[x].l | (uint64_t)(unsigned long)(a)[(x) + 1].l << 32))
/* preadv/pwritev/preadv2/pwritev2 pass pos as (pos_l, pos_h) at both widths;
 * the kernel's pos_from_hilo shifts pos_h out entirely on 64-bit. */
#ifdef __LP64__
#define FBX_HILO(lo, hi) ((off_t)(lo))
#else
#define FBX_HILO(lo, hi) ((off_t)((uint64_t)(unsigned long)(lo) | (uint64_t)(unsigned long)(hi) << 32))
#endif

/* The kernel's sigset_t is 64 bits, the libc's 1024: the first 8 bytes of
 * the libc set are the kernel set, in the same bit order. A size other than
 * the kernel's is EINVAL, as rt_sig* answer it. */
#define FBX_KSIGSET 8
static int ksig_in(const void *k, size_t size, sigset_t *out)
{
	if (size != FBX_KSIGSET) { errno = EINVAL; return -1; }
	sigemptyset(out);
	memcpy(out, k, FBX_KSIGSET);
	return 0;
}
static void ksig_out(const sigset_t *in, void *k)
{
	memcpy(k, in, FBX_KSIGSET);
}

/* riscv's struct sigaction for rt_sigaction (asm-generic: no sa_restorer). */
struct fbx_ksigaction {
	void (*handler)(int);
	unsigned long flags;
	unsigned char mask[FBX_KSIGSET];
};

#ifndef __LP64__
/* riscv32's getitimer, setitimer, getrusage and waitid carry the 32-bit
 * __kernel_old_timeval; the libc structs here carry 64-bit time. */
struct fbx_old_timeval { long tv_sec, tv_usec; };
struct fbx_old_itimerval { struct fbx_old_timeval it_interval, it_value; };
static void tv_out(const struct timeval *t, struct fbx_old_timeval *o)
{
	o->tv_sec = (long)t->tv_sec;
	o->tv_usec = (long)t->tv_usec;
}
static void tv_in(const struct fbx_old_timeval *o, struct timeval *t)
{
	t->tv_sec = o->tv_sec;
	t->tv_usec = o->tv_usec;
}
static void rusage_out(const struct rusage *ru, void *k)
{
	struct fbx_old_timeval *t = k;
	tv_out(&ru->ru_utime, &t[0]);
	tv_out(&ru->ru_stime, &t[1]);
	memcpy(&t[2], &ru->ru_maxrss, 14 * sizeof(long));
}
#endif

/* The error-number returns (posix_fadvise, clock_nanosleep) as syscall()'s. */
static long eret(int e)
{
	if (e) return fail(e);
	return 0;
}

/* The time left of a relative timeout after a wait that began at `t0`, which
 * ppoll and pselect6 write back (Linux does, unless the personality says
 * STICKY_TIMEOUTS; glibc's wrappers hide it, a raw caller sees it). */
static void timeout_left(struct timespec *ts, const struct timespec *t0)
{
	struct timespec t1;
	if (clock_gettime(CLOCK_MONOTONIC, &t1)) return;
	long long left = ((long long)ts->tv_sec - (t1.tv_sec - t0->tv_sec)) * 1000000000LL
	               + ts->tv_nsec - (t1.tv_nsec - t0->tv_nsec);
	if (left < 0) left = 0;
	ts->tv_sec = left / 1000000000LL;
	ts->tv_nsec = left % 1000000000LL;
}

static long sys_ppoll(struct pollfd *fds, unsigned n, struct timespec *ts, const void *ksig, size_t size)
{
	sigset_t set, *mask = 0;
	if (ksig) {
		if (ksig_in(ksig, size, &set)) return -1;
		mask = &set;
	}
	struct timespec t0, copy;
	if (ts) {
		copy = *ts;
		clock_gettime(CLOCK_MONOTONIC, &t0);
	}
	long r = ppoll(fds, n, ts ? &copy : 0, mask);
	int e = errno;
	if (ts) timeout_left(ts, &t0);
	errno = e;
	return r;
}

/* pselect6's sixth argument points at { const sigset_t *ss; size_t ss_len }. */
static long sys_pselect6(int n, fd_set *r, fd_set *w, fd_set *x, struct timespec *ts, const void *sig)
{
	sigset_t set, *mask = 0;
	if (sig) {
		const struct { const void *ss; size_t len; } *s6 = sig;
		if (s6->ss) {
			if (ksig_in(s6->ss, s6->len, &set)) return -1;
			mask = &set;
		}
	}
	struct timespec t0, copy;
	if (ts) {
		copy = *ts;
		clock_gettime(CLOCK_MONOTONIC, &t0);
	}
	long ret = pselect(n, r, w, x, ts ? &copy : 0, mask);
	int e = errno;
	if (ts) timeout_left(ts, &t0);
	errno = e;
	return ret;
}

static long sys_rt_sigaction(int sig, const struct fbx_ksigaction *ka, struct fbx_ksigaction *ko, size_t size)
{
	if (size != FBX_KSIGSET) return fail(EINVAL);
	struct sigaction sa, old;
	if (ka) {
		memset(&sa, 0, sizeof sa);
		sa.sa_handler = ka->handler;
		sa.sa_flags = (int)ka->flags;
		memcpy(&sa.sa_mask, ka->mask, FBX_KSIGSET);
	}
	if (sigaction(sig, ka ? &sa : 0, ko ? &old : 0)) return -1;
	if (ko) {
		ko->handler = old.sa_handler;
		ko->flags = (unsigned long)(unsigned)old.sa_flags;
		memcpy(ko->mask, &old.sa_mask, FBX_KSIGSET);
	}
	return 0;
}

static long sys_rt_sigprocmask(int how, const void *kset, void *kold, size_t size)
{
	sigset_t set, old;
	if (size != FBX_KSIGSET) return fail(EINVAL);
	if (kset) ksig_in(kset, size, &set);
	int e = pthread_sigmask(how, kset ? &set : 0, &old);
	if (e) return fail(e);
	if (kold) ksig_out(&old, kold);
	return 0;
}

/* The kernel returns the bytes of cpumask it wrote: the CPUs it knows,
 * rounded up to whole longs, and refuses a mask shorter than that or not a
 * whole number of longs. */
static long sys_sched_getaffinity(pid_t pid, size_t len, void *mask)
{
	long ncpu = sysconf(_SC_NPROCESSORS_CONF);
	if (ncpu < 1) ncpu = 1;
	size_t need = (ncpu + 8 * sizeof(long) - 1) / (8 * sizeof(long)) * sizeof(long);
	if (len < need || len % sizeof(long)) return fail(EINVAL);
	if (sched_getaffinity(pid, len, mask)) return -1;
	return (long)need;
}

/* tkill/tgkill: this thread is raise(), which is tgkill(getpid(), gettid(),
 * sig) on Linux. Another thread of this process is found by its tid in the
 * thread list and signalled as pthread_kill() signals it; the list is held
 * across the call, so the thread cannot exit and be freed under it (musl's
 * __tl_lock is recursive, so a handler the call runs may still create or
 * end threads). A tid in no list is ESRCH: the host's thread_signal drops a
 * signal for an unknown tid and reports success, so it cannot be asked.
 * Another process's thread is reachable only as that process:
 * tgkill(pid, pid, sig) on its main thread is kill(pid, sig), which differs
 * from Linux only for a process with more than one thread; any other thread
 * of another process is ESRCH. */
static long sys_tgkill(pid_t tgid, pid_t tid, int sig)
{
	if (tid <= 0 || (tgid != -1 && tgid <= 0) || sig < 0 || sig >= _NSIG) return fail(EINVAL);
	if (tgid == -1 || tgid == getpid()) {
		if (tid == gettid()) return sig ? (raise(sig) ? -1 : 0) : 0;
		pthread_t self = __pthread_self(), t;
		int e = ESRCH;
		__tl_lock();
		for (t = self->next; t != self; t = t->next) {
			/* The main thread's struct carries the lock sentinel, not
			 * its tid, which is the pid (gettid.c). */
			int ttid = t->tid == WASIX_INITIAL_LOCK_TID ? getpid() : t->tid;
			if (ttid == tid) {
				e = pthread_kill(t, sig);
				break;
			}
		}
		__tl_unlock();
		return e ? fail(e) : 0;
	}
	if (tid == tgid) return kill(tgid, sig);
	return fail(ESRCH);
}

/* close_range(first, last, flags): CLOSE_RANGE_CLOEXEC marks instead of
 * closing; CLOSE_RANGE_UNSHARE is satisfied without copying, since only the
 * calling thread can be sharing this process's descriptor table and the
 * call then acts on it exactly as on a private copy, except toward sibling
 * threads, which a multi-threaded caller would see (EINVAL there). */
#define FBX_CLOSE_RANGE_UNSHARE (1U << 1)
#define FBX_CLOSE_RANGE_CLOEXEC (1U << 2)
static long sys_close_range(unsigned first, unsigned last, unsigned flags)
{
	if (flags & ~(FBX_CLOSE_RANGE_UNSHARE | FBX_CLOSE_RANGE_CLOEXEC) || first > last) return fail(EINVAL);
	if ((flags & FBX_CLOSE_RANGE_UNSHARE) && libc.threads_minus_1) return fail(EINVAL);
	/* No descriptor is numbered at or above the hard RLIMIT_NOFILE unless
	 * the limit was lowered after it was opened; the soft limit alone would
	 * miss descriptors opened under a raised soft limit since lowered. */
	struct rlimit rl;
	long max = 1 << 20;
	if (!getrlimit(RLIMIT_NOFILE, &rl) && rl.rlim_max != RLIM_INFINITY && rl.rlim_max < (rlim_t)max)
		max = (long)rl.rlim_max;
	if ((unsigned long)last >= (unsigned long)max) last = (unsigned)max - 1;
	for (unsigned long fd = first; fd <= last; fd++) {
		if (flags & FBX_CLOSE_RANGE_CLOEXEC) {
			int fl = fcntl((int)fd, F_GETFD);
			if (fl >= 0) fcntl((int)fd, F_SETFD, fl | FD_CLOEXEC);
		} else {
			int e = errno;
			close((int)fd);
			errno = e;
		}
	}
	return 0;
}

/* execveat(dirfd, path, argv, envp, flags) through fexecve() on the file it
 * names, opened close-on-exec so the program does not inherit it. */
static long sys_execveat(int dirfd, const char *path, char *const argv[], char *const envp[], int flags)
{
	if (flags & ~(AT_EMPTY_PATH | AT_SYMLINK_NOFOLLOW)) return fail(EINVAL);
	if (!path[0]) {
		if (!(flags & AT_EMPTY_PATH)) return fail(ENOENT);
		return fexecve(dirfd, argv, envp);
	}
	if (path[0] == '/' || dirfd == AT_FDCWD) {
		if (!(flags & AT_SYMLINK_NOFOLLOW)) return execve(path, argv, envp);
	}
	int fd = openat(dirfd, path, O_RDONLY | O_CLOEXEC | ((flags & AT_SYMLINK_NOFOLLOW) ? O_NOFOLLOW : 0));
	if (fd < 0) return errno == ELOOP && (flags & AT_SYMLINK_NOFOLLOW) ? fail(ELOOP) : -1;
	fexecve(fd, argv, envp);
	int e = errno;
	close(fd);
	return fail(e);
}

/* openat's mode, by F's FBX_VA_FLAGGED condition. */
static long sys_openat(int dirfd, const char *path, int flags, va_list ap)
{
	mode_t mode = 0;
	if ((flags & O_CREAT) || (flags & O_TMPFILE) == O_TMPFILE) mode = (mode_t)va_arg(ap, int);
	return openat(dirfd, path, flags, mode);
}

/* fcntl's argument, by F's FBX_VA_FCNTL table (a command not listed fails
 * EINVAL without reading, as fcntl() itself does). */
static long sys_fcntl(int fd, int cmd, va_list ap)
{
	switch (cmd) {
#define X(c, kind, type) case c: return fbx_fcntl_##kind(fd, cmd, ap);
#define fbx_fcntl_NONE(fd, cmd, ap) fcntl(fd, cmd)
#define fbx_fcntl_I32(fd, cmd, ap) fcntl(fd, cmd, va_arg(ap, int))
#define fbx_fcntl_PTR(fd, cmd, ap) fcntl(fd, cmd, va_arg(ap, void *))
	FBX_VA_FCNTL(X)
#undef X
	default:
		return fail(EINVAL);
	}
}

/* ioctl's argument, by F's FBX_VA_IOCTL table; an unlisted request's
 * argument is the kernel's unsigned long, handed on unchanged. */
static long sys_ioctl(int fd, int req, va_list ap)
{
	switch ((unsigned)req) {
#define X(r, kind, type) case r: return fbx_ioctl_##kind(fd, req, ap);
#define fbx_ioctl_NONE(fd, req, ap) ioctl(fd, req)
#define fbx_ioctl_I32(fd, req, ap) ioctl(fd, req, va_arg(ap, int))
#define fbx_ioctl_PTR(fd, req, ap) ioctl(fd, req, va_arg(ap, void *))
	FBX_VA_IOCTL(X)
#undef X
	default:
		return ioctl(fd, req, va_arg(ap, unsigned long));
	}
}

/* The kernel's brk never fails by -1: it returns the break, moved if it
 * could be. This libc's heap is dlmalloc's through sbrk, and moving the
 * break under it would corrupt the heap, so the break never moves (musl's
 * own brk() refuses every move too): the answer is the current break, which
 * is the kernel's answer for a move it declines. */
static long sys_brk(void *addr)
{
	(void)addr;
	return (long)sbrk(0);
}

/* The raw clone(flags, stack, ptid, tls, ctid) as fork: the shape whose
 * child is a new process with a copy of this one, SIGCHLD as the exit signal
 * and no new stack (the raw call's child returns from syscall() as fork's
 * does). A namespace is EPERM, as unshare() answers; anything else (a
 * thread, shared memory or descriptors, another exit signal, a new stack the
 * child must run on) is ENOSYS, for the reasons src/linux/clone.c gives. */
static long sys_clone(unsigned long flags, void *stack, pid_t *ptid, void *tls, pid_t *ctid)
{
	(void)tls;
	unsigned long ns = CLONE_NEWNS | CLONE_NEWCGROUP | CLONE_NEWUTS | CLONE_NEWIPC
	                 | CLONE_NEWUSER | CLONE_NEWPID | CLONE_NEWNET;
	if (flags & ns) return fail(EPERM);
	if ((flags & 0xff) != SIGCHLD || stack
	    || (flags & ~0xffUL & ~(unsigned long)(CLONE_PARENT_SETTID | CLONE_CHILD_SETTID)))
		return fail(ENOSYS);
	pid_t p = fork();
	if (p > 0 && (flags & CLONE_PARENT_SETTID) && ptid) *ptid = p;
	if (p == 0 && (flags & CLONE_CHILD_SETTID) && ctid) *ctid = gettid();
	return p;
}

/* The kernel's getpriority returns 20 - nice, so that no success is -1. */
static long sys_getpriority(int which, id_t who)
{
	errno = 0;
	int r = getpriority(which, who);
	if (r == -1 && errno) return -1;
	return 20 - r;
}

/* firebox#XSS — the kernel's getcwd(2), not libc's: it never allocates. The
 * path is measured first, so a size too small for it (0 included) is ERANGE,
 * and only a size that fits meets the buffer: a NULL one is EFAULT (LTP
 * getcwd01). getcwd(NULL, size) in libc now allocates, as musl's does, so it
 * cannot be handed the caller's arguments. */
static long sys_getcwd(char *buf, size_t size)
{
	char tmp[PATH_MAX];
	if (!getcwd(tmp, sizeof tmp)) return -1;
	size_t len = strlen(tmp) + 1;
	if (len > size) {
		errno = ERANGE;
		return -1;
	}
	if (!buf) {
		errno = EFAULT;
		return -1;
	}
	memcpy(buf, tmp, len);
	return (long)len;
}

static long sys_getcpu(unsigned *cpu, unsigned *node, void *cache)
{
	(void)cache;
	int c = sched_getcpu();
	if (c < 0) return -1;
	if (cpu) *cpu = (unsigned)c;
	if (node) *node = 0; /* one NUMA node, as on any non-NUMA Linux machine */
	return 0;
}

/* waitid's fifth argument, the child's rusage, has no source here: a raw
 * caller asking for it is refused rather than handed zeros. */
static long sys_waitid(idtype_t type, id_t id, siginfo_t *info, int options, void *ru)
{
	if (ru) return fail(ENOSYS);
	return waitid(type, id, info, options);
}

static long sys_exit(int code)
{
	/* SYS_exit ends the calling THREAD; for the only thread that is the
	 * process. Another thread's raw exit, which skips its TLS destructors
	 * and its pthread_exit bookkeeping, has no equivalent here. */
	if (libc.threads_minus_1) return fail(ENOSYS);
	_Exit(code);
}

/* The kernel checks CAP_SYS_BOOT before the magic numbers, and no Firebox
 * process holds it: reboot() answers for every argument (EPERM). */
static long sys_reboot(int magic, int magic2, int cmd, void *arg)
{
	(void)magic;
	(void)magic2;
	(void)arg;
	return reboot(cmd);
}

/* ---- the dispatch ---------------------------------------------------------- */

#define P(x) (a[x].p)
#define I(x) (a[x].i)
#define L(x) (a[x].l)
#define U(x) ((unsigned)a[x].i)
#define UL(x) ((unsigned long)a[x].l)

static long dispatch(long n, union fbx_arg *a, va_list ap)
{
	switch (n) {
	case SYS_gettid: return gettid();
	case SYS_getrandom: return getrandom(P(0), (size_t)L(1), U(2));
	case SYS_statx: return statx(I(0), P(1), I(2), U(3), P(4));
	case SYS_copy_file_range: return copy_file_range(I(0), P(1), I(2), P(3), (size_t)L(4), U(5));
	case FBX_SYS_SENDFILE: return sendfile(I(0), I(1), P(2), (size_t)L(3));
	/* The row read (uaddr, op); the operation decides the rest. */
	case SYS_futex: return sys_futex(P(0), I(1), ap);

	case SYS_setxattr: return setxattr(P(0), P(1), P(2), (size_t)L(3), I(4));
	case SYS_lsetxattr: return lsetxattr(P(0), P(1), P(2), (size_t)L(3), I(4));
	case SYS_fsetxattr: return fsetxattr(I(0), P(1), P(2), (size_t)L(3), I(4));
	case SYS_getxattr: return getxattr(P(0), P(1), P(2), (size_t)L(3));
	case SYS_lgetxattr: return lgetxattr(P(0), P(1), P(2), (size_t)L(3));
	case SYS_fgetxattr: return fgetxattr(I(0), P(1), P(2), (size_t)L(3));
	case SYS_listxattr: return listxattr(P(0), P(1), (size_t)L(2));
	case SYS_llistxattr: return llistxattr(P(0), P(1), (size_t)L(2));
	case SYS_flistxattr: return flistxattr(I(0), P(1), (size_t)L(2));
	case SYS_removexattr: return removexattr(P(0), P(1));
	case SYS_lremovexattr: return lremovexattr(P(0), P(1));
	case SYS_fremovexattr: return fremovexattr(I(0), P(1));
	case SYS_getcwd: return sys_getcwd(P(0), (size_t)L(1));
	case SYS_eventfd2: return eventfd(U(0), I(1));
	case SYS_epoll_create1: return epoll_create1(I(0));
	case SYS_epoll_ctl: return epoll_ctl(I(0), I(1), I(2), P(3));
	case SYS_epoll_pwait: {
		sigset_t set;
		if (P(4) && ksig_in(P(4), (size_t)L(5), &set)) return -1;
		return epoll_pwait(I(0), P(1), I(2), I(3), P(4) ? &set : 0);
	}
	case SYS_dup: return dup(I(0));
	case SYS_dup3: return dup3(I(0), I(1), I(2));
	case FBX_SYS_FCNTL: return sys_fcntl(I(0), I(1), ap);
	case SYS_inotify_init1: return inotify_init1(I(0));
	case SYS_inotify_add_watch: return inotify_add_watch(I(0), P(1), U(2));
	case SYS_inotify_rm_watch: return inotify_rm_watch(I(0), I(1));
	case SYS_ioctl: return sys_ioctl(I(0), I(1), ap);
	case SYS_flock: return flock(I(0), I(1));
	case SYS_mknodat: return mknodat(I(0), P(1), (mode_t)U(2), (dev_t)U(3));
	case SYS_mkdirat: return mkdirat(I(0), P(1), (mode_t)U(2));
	case SYS_unlinkat: return unlinkat(I(0), P(1), I(2));
	case SYS_symlinkat: return symlinkat(P(0), I(1), P(2));
	case SYS_linkat: return linkat(I(0), P(1), I(2), P(3), I(4));
	case SYS_umount2: return umount2(P(0), I(1));
	case SYS_mount: return mount(P(0), P(1), P(2), UL(3), P(4));
	/* The kernel's faccessat and fchmodat take no flags; faccessat2 and
	 * fchmodat2 do. */
	case SYS_faccessat: return faccessat(I(0), P(1), I(2), 0);
	case SYS_faccessat2: return faccessat(I(0), P(1), I(2), I(3));
	case SYS_chdir: return chdir(P(0));
	case SYS_fchdir: return fchdir(I(0));
	case SYS_chroot: return chroot(P(0));
	case SYS_fchmod: return fchmod(I(0), (mode_t)U(1));
	case SYS_fchmodat: return fchmodat(I(0), P(1), (mode_t)U(2), 0);
	case SYS_fchmodat2: return fchmodat(I(0), P(1), (mode_t)U(2), I(3));
	case SYS_fchownat: return fchownat(I(0), P(1), (uid_t)U(2), (gid_t)U(3), I(4));
	case SYS_fchown: return fchown(I(0), (uid_t)U(1), (gid_t)U(2));
	case SYS_openat: return sys_openat(I(0), P(1), I(2), ap);
	case SYS_close: return close(I(0));
	case SYS_vhangup: return vhangup();
	case SYS_pipe2: return pipe2(P(0), I(1));
	case SYS_quotactl: return quotactl(I(0), P(1), I(2), P(3));
	case SYS_getdents64: return getdents(I(0), P(1), (size_t)L(2));
	case SYS_read: return read(I(0), P(1), (size_t)L(2));
	case SYS_write: return write(I(0), P(1), (size_t)L(2));
	case SYS_readv: return readv(I(0), P(1), I(2));
	case SYS_writev: return writev(I(0), P(1), I(2));
	case SYS_preadv: return preadv(I(0), P(1), I(2), FBX_HILO(L(3), L(4)));
	case SYS_pwritev: return pwritev(I(0), P(1), I(2), FBX_HILO(L(3), L(4)));
	case SYS_preadv2: return preadv2(I(0), P(1), I(2), FBX_HILO(L(3), L(4)), I(5));
	case SYS_pwritev2: return pwritev2(I(0), P(1), I(2), FBX_HILO(L(3), L(4)), I(5));
	case FBX_SYS_PSELECT6: return sys_pselect6(I(0), P(1), P(2), P(3), P(4), P(5));
	case FBX_SYS_PPOLL: return sys_ppoll(P(0), U(1), P(2), P(3), (size_t)L(4));
	case SYS_signalfd4: {
		sigset_t set;
		if (ksig_in(P(1), (size_t)L(2), &set)) return -1;
		return signalfd(I(0), &set, I(3));
	}
	case SYS_vmsplice: return vmsplice(I(0), P(1), (size_t)L(2), U(3));
	case SYS_splice: return splice(I(0), P(1), I(2), P(3), (size_t)L(4), U(5));
	case SYS_tee: return tee(I(0), I(1), (size_t)L(2), U(3));
	case SYS_readlinkat: return readlinkat(I(0), P(1), P(2), (size_t)I(3));
	case SYS_sync: sync(); return 0;
	case SYS_fsync: return fsync(I(0));
	case SYS_fdatasync: return fdatasync(I(0));
	case SYS_timerfd_create: return timerfd_create(I(0), I(1));
	case FBX_SYS_TIMERFD_SETTIME: return timerfd_settime(I(0), I(1), P(2), P(3));
	case FBX_SYS_TIMERFD_GETTIME: return timerfd_gettime(I(0), P(1));
	/* A NULL pathname is futimens() on dirfd, the kernel's own reading. */
	case FBX_SYS_UTIMENSAT:
		if (!P(1)) return futimens(I(0), P(2));
		return utimensat(I(0), P(1), P(2), I(3));
	case SYS_acct: return acct(P(0));
	/* The kernel's personality takes an unsigned int. */
	case SYS_personality: return personality((unsigned long)U(0));
	case SYS_exit: return sys_exit(I(0));
	case SYS_exit_group: _Exit(I(0));
	case SYS_waitid: return sys_waitid((idtype_t)I(0), (id_t)U(1), P(2), I(3), P(4));
	case SYS_unshare: return unshare(I(0));
#ifdef __LP64__
	case SYS_getitimer: return getitimer(I(0), P(1));
	case SYS_setitimer: return setitimer(I(0), P(1), P(2));
	case SYS_getrusage: return getrusage(I(0), P(1));
#else
	case SYS_getitimer: {
		struct itimerval it;
		struct fbx_old_itimerval *o = P(1);
		if (getitimer(I(0), &it)) return -1;
		tv_out(&it.it_interval, &o->it_interval);
		tv_out(&it.it_value, &o->it_value);
		return 0;
	}
	case SYS_setitimer: {
		struct itimerval it, old;
		const struct fbx_old_itimerval *in = P(1);
		struct fbx_old_itimerval *o = P(2);
		if (in) {
			tv_in(&in->it_interval, &it.it_interval);
			tv_in(&in->it_value, &it.it_value);
		}
		if (setitimer(I(0), in ? &it : 0, o ? &old : 0)) return -1;
		if (o) {
			tv_out(&old.it_interval, &o->it_interval);
			tv_out(&old.it_value, &o->it_value);
		}
		return 0;
	}
	case SYS_getrusage: {
		struct rusage ru;
		if (getrusage(I(0), &ru)) return -1;
		rusage_out(&ru, P(1));
		return 0;
	}
#endif
	case FBX_SYS_CLOCK_SETTIME: return clock_settime(I(0), P(1));
	case FBX_SYS_CLOCK_GETTIME: return clock_gettime(I(0), P(1));
	case FBX_SYS_CLOCK_GETRES: return clock_getres(I(0), P(1));
	case FBX_SYS_CLOCK_NANOSLEEP: return eret(clock_nanosleep(I(0), I(1), P(2), P(3)));
	case SYS_syslog: return klogctl(I(0), P(1), I(2));
	case SYS_ptrace: return ptrace((int)L(0), (pid_t)L(1), P(2), P(3));
	case SYS_sched_setparam: return sched_setparam(I(0), P(1));
	case SYS_sched_setscheduler: return sched_setscheduler(I(0), I(1), P(2));
	case SYS_sched_getscheduler: return sched_getscheduler(I(0));
	case SYS_sched_getparam: return sched_getparam(I(0), P(1));
	case SYS_sched_setaffinity: return sched_setaffinity(I(0), (size_t)L(1), P(2));
	case SYS_sched_getaffinity: return sys_sched_getaffinity(I(0), (size_t)L(1), P(2));
	case SYS_sched_yield: return sched_yield();
	case SYS_sched_get_priority_max: return sched_get_priority_max(I(0));
	case SYS_sched_get_priority_min: return sched_get_priority_min(I(0));
	case FBX_SYS_SCHED_RR_GET_INTERVAL: return sched_rr_get_interval(I(0), P(1));
	case SYS_kill: return kill(I(0), I(1));
	case SYS_tkill: return sys_tgkill(-1, I(0), I(1));
	case SYS_tgkill: return sys_tgkill(I(0), I(1), I(2));
	case SYS_sigaltstack: return sigaltstack(P(0), P(1));
	case SYS_rt_sigsuspend: {
		sigset_t set;
		if (ksig_in(P(0), (size_t)L(1), &set)) return -1;
		return sigsuspend(&set);
	}
	case SYS_rt_sigaction: return sys_rt_sigaction(I(0), P(1), P(2), (size_t)L(3));
	case SYS_rt_sigprocmask: return sys_rt_sigprocmask(I(0), P(1), P(2), (size_t)L(3));
	case SYS_rt_sigpending: {
		sigset_t set;
		if ((size_t)L(1) > FBX_KSIGSET) return fail(EINVAL);
		if (sigpending(&set)) return -1;
		memcpy(P(0), &set, (size_t)L(1));
		return 0;
	}
	case FBX_SYS_RT_SIGTIMEDWAIT: {
		sigset_t set;
		if (ksig_in(P(0), (size_t)L(3), &set)) return -1;
		return sigtimedwait(&set, P(1), P(2));
	}
	case SYS_setpriority: return setpriority(I(0), (id_t)U(1), I(2));
	case SYS_getpriority: return sys_getpriority(I(0), (id_t)U(1));
	case SYS_reboot: return sys_reboot(I(0), I(1), I(2), P(3));
	case SYS_setregid: return setregid((gid_t)U(0), (gid_t)U(1));
	case SYS_setgid: return setgid((gid_t)U(0));
	case SYS_setreuid: return setreuid((uid_t)U(0), (uid_t)U(1));
	case SYS_setuid: return setuid((uid_t)U(0));
	case SYS_setresuid: return setresuid((uid_t)U(0), (uid_t)U(1), (uid_t)U(2));
	case SYS_getresuid: return getresuid(P(0), P(1), P(2));
	case SYS_setresgid: return setresgid((gid_t)U(0), (gid_t)U(1), (gid_t)U(2));
	case SYS_getresgid: return getresgid(P(0), P(1), P(2));
	case SYS_setfsuid: return setfsuid((uid_t)U(0));
	case SYS_setfsgid: return setfsgid((gid_t)U(0));
	case SYS_times: return (long)times(P(0));
	case SYS_setpgid: return setpgid(I(0), I(1));
	case SYS_getpgid: return getpgid(I(0));
	case SYS_getsid: return getsid(I(0));
	case SYS_setsid: return setsid();
	case SYS_getgroups: return getgroups(I(0), P(1));
	case SYS_setgroups: return setgroups((size_t)I(0), P(1));
	case SYS_uname: return uname(P(0));
	case SYS_sethostname: return sethostname(P(0), (size_t)I(1));
	case SYS_setdomainname: return setdomainname(P(0), (size_t)I(1));
	case SYS_umask: return umask((mode_t)U(0));
	case SYS_prctl: return prctl(I(0), UL(1), UL(2), UL(3), UL(4));
	case SYS_getcpu: return sys_getcpu(P(0), P(1), P(2));
	case FBX_SYS_CLOCK_ADJTIME: return clock_adjtime(I(0), P(1));
	case SYS_getpid: return getpid();
	case SYS_getppid: return getppid();
	case SYS_getuid: return getuid();
	case SYS_geteuid: return geteuid();
	case SYS_getgid: return getgid();
	case SYS_getegid: return getegid();
	case SYS_sysinfo: return sysinfo(P(0));
	case SYS_msgget: return msgget((key_t)I(0), I(1));
	case SYS_msgrcv: return msgrcv(I(0), P(1), (size_t)L(2), L(3), I(4));
	case SYS_msgsnd: return msgsnd(I(0), P(1), (size_t)L(2), I(3));
	case SYS_semget: return semget((key_t)I(0), I(1), I(2));
	case FBX_SYS_SEMTIMEDOP: return semtimedop(I(0), P(1), (size_t)L(2), P(3));
	case SYS_semop: return semop(I(0), P(1), (size_t)L(2));
	case SYS_shmget: return shmget((key_t)I(0), (size_t)L(1), I(2));
	case SYS_shmat: return (long)shmat(I(0), P(1), I(2));
	case SYS_shmdt: return shmdt(P(0));
	case SYS_socket: return socket(I(0), I(1), I(2));
	case SYS_socketpair: return socketpair(I(0), I(1), I(2), P(3));
	case SYS_bind: return bind(I(0), P(1), (socklen_t)U(2));
	case SYS_listen: return listen(I(0), I(1));
	case SYS_accept: return accept(I(0), P(1), P(2));
	case SYS_connect: return connect(I(0), P(1), (socklen_t)U(2));
	case SYS_getsockname: return getsockname(I(0), P(1), P(2));
	case SYS_getpeername: return getpeername(I(0), P(1), P(2));
	case SYS_sendto: return sendto(I(0), P(1), (size_t)L(2), I(3), P(4), (socklen_t)U(5));
	case SYS_recvfrom: return recvfrom(I(0), P(1), (size_t)L(2), I(3), P(4), P(5));
	case SYS_setsockopt: return setsockopt(I(0), I(1), I(2), P(3), (socklen_t)U(4));
	case SYS_getsockopt: return getsockopt(I(0), I(1), I(2), P(3), P(4));
	case SYS_shutdown: return shutdown(I(0), I(1));
	case SYS_sendmsg: return sendmsg(I(0), P(1), I(2));
	case SYS_recvmsg: return recvmsg(I(0), P(1), I(2));
	case SYS_brk: return sys_brk(P(0));
	case SYS_munmap: return munmap(P(0), (size_t)L(1));
	case SYS_mremap: {
		void *na = (I(3) & MREMAP_FIXED) ? va_arg(ap, void *) : 0;
		return (long)mremap(P(0), (size_t)L(1), (size_t)L(2), I(3), na);
	}
	case SYS_clone: return sys_clone(UL(0), P(1), P(2), P(3), P(4));
	case SYS_execve: return execve(P(0), P(1), P(2));
#ifdef SYS_mmap2
	case FBX_SYS_MMAP: return (long)mmap(P(0), (size_t)L(1), I(2), I(3), I(4), (off_t)UL(5) * 4096);
#else
	case FBX_SYS_MMAP: return (long)mmap(P(0), (size_t)L(1), I(2), I(3), I(4), (off_t)L(5));
#endif
	case SYS_swapon: return swapon(P(0), I(1));
	case SYS_swapoff: return swapoff(P(0));
	/* The kernel refuses a start that is not page-aligned; musl's mprotect()
	 * rounds it down first, so the raw call checks before handing it on. */
	case SYS_mprotect:
		if ((uintptr_t)P(0) & ((uintptr_t)sysconf(_SC_PAGESIZE) - 1)) return fail(EINVAL);
		return mprotect(P(0), (size_t)L(1), I(2));
	case SYS_msync: return msync(P(0), (size_t)L(1), I(2));
	case SYS_mlock: return mlock(P(0), (size_t)L(1));
	case SYS_munlock: return munlock(P(0), (size_t)L(1));
	case SYS_mlockall: return mlockall(I(0));
	case SYS_munlockall: return munlockall();
	case SYS_mincore: return mincore(P(0), (size_t)L(1), P(2));
	case SYS_madvise: return madvise(P(0), (size_t)L(1), I(2));
	case SYS_accept4: return accept4(I(0), P(1), P(2), I(3));
	case FBX_SYS_RECVMMSG: return recvmmsg(I(0), P(1), U(2), U(3), P(4));
	case SYS_prlimit64: return prlimit(I(0), I(1), P(2), P(3));
	case SYS_name_to_handle_at: return name_to_handle_at(I(0), P(1), P(2), P(3), I(4));
	case SYS_open_by_handle_at: return open_by_handle_at(I(0), P(1), I(2));
	case SYS_syncfs: return syncfs(I(0));
	case SYS_setns: return setns(I(0), I(1));
	case SYS_sendmmsg: return sendmmsg(I(0), P(1), U(2), U(3));
	case SYS_process_vm_readv: return process_vm_readv(I(0), P(1), UL(2), P(3), UL(4), UL(5));
	case SYS_process_vm_writev: return process_vm_writev(I(0), P(1), UL(2), P(3), UL(4), UL(5));
	case SYS_renameat2: return renameat2(I(0), P(1), I(2), P(3), U(4));
	case SYS_execveat: return sys_execveat(I(0), P(1), P(2), P(3), I(4));
	/* membarrier's third argument (cpu_id, Linux 5.10) is read by no command
	 * this libc implements. */
	case SYS_membarrier: return membarrier(I(0), I(1));
	case SYS_mlock2: return mlock2(P(0), (size_t)L(1), U(2));
	case FBX_SYS_CLOSE_RANGE: return sys_close_range(U(0), U(1), U(2));
#ifdef __LP64__
	case SYS_statfs: return statfs(P(0), P(1));
	case SYS_fstatfs: return fstatfs(I(0), P(1));
	case SYS_truncate: return truncate(P(0), FBX_OFF(a, 1));
	case SYS_ftruncate: return ftruncate(I(0), FBX_OFF(a, 1));
	case SYS_lseek: return lseek(I(0), (off_t)L(1), I(2));
	case SYS_newfstatat: return fstatat(I(0), P(1), P(2), I(3));
	case SYS_fstat: return fstat(I(0), P(1));
	case SYS_nanosleep: return nanosleep(P(0), P(1));
	case SYS_getrlimit: return getrlimit(I(0), P(1));
	case SYS_setrlimit: return setrlimit(I(0), P(1));
	case SYS_gettimeofday: return gettimeofday(P(0), P(1));
	case SYS_settimeofday: return settimeofday(P(0), P(1));
	case SYS_adjtimex: return adjtimex(P(0));
	case SYS_wait4: return wait4(I(0), P(1), I(2), P(3));
	case SYS_fadvise64: return eret(posix_fadvise(I(0), FBX_OFF(a, 1), FBX_OFF(a, 2), I(3)));
	case SYS_sync_file_range: return sync_file_range(I(0), FBX_OFF(a, 1), FBX_OFF(a, 2), U(3));
	case SYS_readahead: return readahead(I(0), FBX_OFF(a, 1), (size_t)L(2));
	case SYS_fallocate: return fallocate(I(0), I(1), FBX_OFF(a, 2), FBX_OFF(a, 3));
	case SYS_pread64: return pread(I(0), P(1), (size_t)L(2), FBX_OFF(a, 3));
	case SYS_pwrite64: return pwrite(I(0), P(1), (size_t)L(2), FBX_OFF(a, 3));
#else
	/* statfs64 and fstatfs64 name the struct's size; this family's struct
	 * statfs is the kernel's statfs64. */
	case SYS_statfs64:
		if ((size_t)L(1) != sizeof(struct statfs)) return fail(EINVAL);
		return statfs(P(0), P(2));
	case SYS_fstatfs64:
		if ((size_t)L(1) != sizeof(struct statfs)) return fail(EINVAL);
		return fstatfs(I(0), P(2));
	case SYS__llseek: {
		off_t r = lseek(I(0), (off_t)((uint64_t)UL(1) << 32 | UL(2)), I(4));
		if (r < 0) return -1;
		*(int64_t *)P(3) = r;
		return 0;
	}
	/* firebox#B67: riscv32's 64-bit arguments, each (lo, hi) in argument
	 * order with no padding (FBX_LL; the end of this file says why). */
	case SYS_truncate64: return truncate(P(0), FBX_LL(a, 1));
	case SYS_ftruncate64: return ftruncate(I(0), FBX_LL(a, 1));
	case SYS_fallocate: return fallocate(I(0), I(1), FBX_LL(a, 2), FBX_LL(a, 4));
	case SYS_pread64: return pread(I(0), P(1), (size_t)UL(2), FBX_LL(a, 3));
	case SYS_pwrite64: return pwrite(I(0), P(1), (size_t)UL(2), FBX_LL(a, 3));
	case SYS_sync_file_range: return sync_file_range(I(0), FBX_LL(a, 1), FBX_LL(a, 3), U(5));
	case SYS_readahead: return readahead(I(0), FBX_LL(a, 1), (size_t)UL(3));
	case SYS_fadvise64_64: return eret(posix_fadvise(I(0), FBX_LL(a, 1), FBX_LL(a, 3), I(5)));
#endif
	default:
		/* Unreachable: every row has its case. */
		return fail(ENOSYS);
	}
}

#undef P
#undef I
#undef L
#undef U
#undef UL

long syscall(long n, ...)
{
	union fbx_arg a[6] = {{0}};
	va_list ap;
	va_start(ap, n);

	switch (n) {
#define X(nr, k1, k2, k3, k4, k5, k6) \
	case nr: FBX_RD_##k1(ap, a[0]); FBX_RD_##k2(ap, a[1]); FBX_RD_##k3(ap, a[2]); \
	         FBX_RD_##k4(ap, a[3]); FBX_RD_##k5(ap, a[4]); FBX_RD_##k6(ap, a[5]); break;
	FBX_VA_SYSCALL(X)
#undef X
	default:
		va_end(ap);
		return fail(ENOSYS);
	}

	long r = dispatch(n, a, ap);
	va_end(ap);
	return r;
}

/*
 * firebox#B67: the numbers this file refuses with ENOSYS although a libc
 * function shares their name, and why.
 *
 *   timer_create, timer_settime, timer_gettime, timer_getoverrun,
 *   timer_delete   a raw caller holds the kernel's integer timer id; this
 *                  libc's timer_t is its own handle, not that id.
 *   mq_open, mq_unlink, mq_timedsend, mq_timedreceive, mq_notify,
 *   mq_getsetattr  the kernel's mq_open takes the name without its leading
 *                  '/', and the descriptor identity of this libc's mqd_t
 *                  behind the host's queues is not the kernel's.
 *   msgctl, semctl, shmctl
 *                  the raw calls carry IPC_64 command bits and, for semctl,
 *                  the union by value; the libc functions take neither.
 * (truncate64, ftruncate64, fallocate, pread64, pwrite64, readahead,
 * sync_file_range and fadvise64_64 are answered at both widths. On wasm32 each
 * 64-bit argument is read as riscv32's kernel takes it: two longs, (lo, hi),
 * in argument order with no alignment padding, as __SYSCALL_LL_E/_O write it
 * (arch/wasm32/syscall_arch.h) and as a 32-bit Linux caller splits it by
 * hand. A caller that passes one whole long long instead is misread, as it is
 * on riscv32 Linux: there it lands by register alignment for every one of
 * these but fallocate; here wasm's variadic buffer aligns the 8-byte slot
 * from the first variadic argument, so the read is wrong for all of them.)
 *
 *   nanosleep (wasm32)
 *                  riscv32 has no 32-bit-time nanosleep (the number exists
 *                  in the table, the kernel lacks it): clock_nanosleep_time64.
 *   memfd_create, remap_file_pages
 *                  no anonymous-file or nonlinear-mapping host capability
 *                  (src/linux/memfd_create.c, remap_file_pages.c).
 *   set_tid_address, set_robust_list, get_robust_list, rt_sigreturn,
 *   rt_sigqueueinfo, rt_tgsigqueueinfo, restart_syscall
 *                  the thread and signal-frame machinery is this libc's own,
 *                  and these would write into it from outside.
 *   capget, capset, pivot_root, init_module, finit_module, delete_module,
 *   kexec_*, seccomp, bpf, perf_event_open, userfaultfd, kcmp, ioprio_*,
 *   mbind, get_mempolicy, set_mempolicy, migrate_pages, move_pages,
 *   pkey_*, add_key, request_key, keyctl, lookup_dcookie, io_setup and the
 *   aio family, io_uring_*, pidfd_*, clone3, openat2, epoll_pwait2,
 *   fanotify_*, the mount-API family, landlock_*, futex_waitv and the
 *   futex2 calls, rseq, riscv_hwprobe, riscv_flush_icache
 *                  no call in this libc. Each is a number Linux kernels are
 *                  built without, or newer than, and callers fall back on
 *                  ENOSYS (glibc on clone3, libuv on io_uring, cc and tokio
 *                  on pidfd_open).
 */
