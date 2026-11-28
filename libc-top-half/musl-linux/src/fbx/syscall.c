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

	long r;
	switch (n) {
	case SYS_gettid:
		r = gettid();
		break;
	case SYS_getrandom:
		r = getrandom(a[0].p, (size_t)a[1].l, (unsigned)a[2].i);
		break;
	case SYS_statx:
		r = statx(a[0].i, a[1].p, a[2].i, (unsigned)a[3].i, a[4].p);
		break;
	case SYS_copy_file_range:
		r = copy_file_range(a[0].i, a[1].p, a[2].i, a[3].p, (size_t)a[4].l, (unsigned)a[5].i);
		break;
	case FBX_SYS_SENDFILE:
		r = sendfile(a[0].i, a[1].i, a[2].p, (size_t)a[3].l);
		break;
	case SYS_futex:
		/* The row read (uaddr, op); the operation decides the rest. */
		r = sys_futex(a[0].p, a[1].i, ap);
		break;
	default:
		/* Unreachable: every row above has its case. */
		r = fail(ENOSYS);
		break;
	}
	va_end(ap);
	return r;
}
