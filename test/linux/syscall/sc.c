/*
 * firebox#B16 L5f: syscall() by number, on the linux family.
 *
 * Every row asserts what Linux does, so the source is its own oracle: on the
 * pinned Docker references (Alpine abbc135a7d39, Debian 37e6c80085f8) every
 * row prints `ok`, and under `firebox run` against the linux provider it must
 * print the same lines. Each errno row prints the return and errno it saw, so
 * the two outputs diff line for line, number by number.
 *
 * The futex rows replay the exact calls of the two consumers this slice
 * serves, because neither the Rust linux target (L2) nor the linux libc++
 * (L12) exists yet:
 *   - Rust std, library/std/src/sys/pal/unix/futex.rs: futex_wait is
 *     FUTEX_WAIT_BITSET|FUTEX_PRIVATE_FLAG with an ABSOLUTE CLOCK_MONOTONIC
 *     timespec (or NULL), a NULL uaddr2 and a full bitset, looped on EINTR;
 *     futex_wake is FUTEX_WAKE|PRIVATE of 1 and reads "> 0" as "woke one";
 *     futex_wake_all is FUTEX_WAKE|PRIVATE of INT_MAX. The std futex Mutex
 *     (sys/sync/mutex/futex.rs: 0 unlocked, 1 locked, 2 contended) is
 *     replayed on top of them.
 *   - libc++, src/atomic.cpp: __platform_wait_on_address is FUTEX_WAIT_PRIVATE
 *     with a RELATIVE timespec ({2, 0} by default) and two trailing int 0s;
 *     __platform_wake_by_address is FUTEX_WAKE_PRIVATE of 1 or INT_MAX with
 *     three trailing int 0s.
 *
 * A number Firebox does not implement must fail -1/ENOSYS. Linux implements
 * those, so on Linux the same rows print the reference result instead
 * (`# ref`), and those lines are the expected diff.
 *
 * Usage: sc <scratch-dir>
 * Output: `ok <row>` or `not ok <row>: <detail>`; the exit status is the
 * number of failed rows. A watchdog thread ends a run that makes no
 * progress for 20 s, naming the last row that finished. Not alarm(): under
 * `firebox run` (and `docker run` without a shell) the suite is PID 1, and
 * Linux ignores a default-action signal sent to init, SIGALRM included.
 *
 * Build (Linux): cc -pthread -o sc sc.c
 * Run the references with `--security-opt seccomp=unconfined`: Docker's
 * default filter answers EPERM for numbers it does not list (422 on arm64,
 * io_uring_setup, bpf, perf_event_open), and the reference is the kernel.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <linux/futex.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <poll.h>
#include <signal.h>
#include <sys/auxv.h>
#include <sys/ioctl.h>
#include <sys/resource.h>
#include <sys/uio.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/random.h>
#include <sys/sendfile.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#if !defined(SYS_futex) && defined(SYS_futex_time64)
#define SYS_futex SYS_futex_time64 /* libc++'s own fallback (atomic.cpp) */
#endif
/* sendfile's number has two spellings: SYS_sendfile64 on 32-bit, SYS_sendfile
 * on 64-bit. */
#ifdef SYS_sendfile64
#define SC_SYS_SENDFILE SYS_sendfile64
#else
#define SC_SYS_SENDFILE SYS_sendfile
#endif
/* The frozen musl 1.2.6 riscv tables stop short of close_range; its
 * asm-generic number is the same on every arch. */
#ifndef SYS_close_range
#define SYS_close_range 436
#endif
#ifndef STATX__RESERVED
#define STATX__RESERVED 0x80000000U
#endif

#ifdef __wasm__
#define ON_FIREBOX 1
#else
#define ON_FIREBOX 0
#endif

static int failures;
static char detail[512];
static const char *scratch;
static const char *last_row = "(start)";
static volatile int64_t progress_ns;
static int64_t now_ns(clockid_t c);
static void progress(const char *row)
{
	last_row = row;
	__atomic_store_n(&progress_ns, now_ns(CLOCK_MONOTONIC), __ATOMIC_SEQ_CST);
}

#define WHY(...) snprintf(detail, sizeof detail, __VA_ARGS__)
#define ROW(name, cond)                                                        \
	do {                                                                       \
		detail[0] = 0;                                                         \
		int row_ok_ = (cond);                                                  \
		if (row_ok_) printf("ok %s%s%s\n", name, detail[0] ? " " : "", detail); \
		else { failures++; printf("not ok %s: %s\n", name, detail); }          \
		fflush(stdout);                                                        \
		progress(name);                                                        \
	} while (0)

static const char *ename(int e)
{
	switch (e) {
	case 0: return "0";
	case EAGAIN: return "EAGAIN";
	case EBADF: return "EBADF";
	case EFAULT: return "EFAULT";
	case EINVAL: return "EINVAL";
	case EISDIR: return "EISDIR";
	case ENOENT: return "ENOENT";
	case ENOSYS: return "ENOSYS";
	case EPERM: return "EPERM";
	case ESRCH: return "ESRCH";
	case ESPIPE: return "ESPIPE";
	case ETIMEDOUT: return "ETIMEDOUT";
	case EOVERFLOW: return "EOVERFLOW";
	case EXDEV: return "EXDEV";
	case EACCES: return "EACCES";
	case EINTR: return "EINTR";
	case EOPNOTSUPP: return "EOPNOTSUPP";
	default: { static char b[16]; snprintf(b, sizeof b, "E%d", e); return b; }
	}
}

/* An errno row: `call` must fail -1 with `want`. Prints what it saw. */
static int fails_with(long r, int e, int want)
{
	WHY("= ret=%ld errno=%s", r, r == -1 ? ename(e) : "-");
	return r == -1 && e == want;
}
#define FAILS(name, call, want)                                                \
	do { errno = 0; long r_ = (call); int e_ = errno;                          \
	     ROW(name, fails_with(r_, e_, want)); } while (0)
/* A success row whose return is stable across hosts. */
#define RETURNS(name, call, want)                                              \
	do { errno = 0; long r_ = (call); int e_ = errno; long w_ = (want);        \
	     ROW(name, (WHY("= ret=%ld errno=%s", r_, r_ == -1 ? ename(e_) : "-"), r_ == w_)); } while (0)

/* A number Firebox does not implement: -1/ENOSYS there; on Linux, the
 * reference result. */
#define UNIMPL(name, call)                                                     \
	do { errno = 0; long r_ = (call); int e_ = errno;                          \
	     if (ON_FIREBOX) ROW(name, fails_with(r_, e_, ENOSYS));                 \
	     else { printf("ok %s # ref ret=%ld errno=%s\n", name, r_,              \
	                   r_ == -1 ? ename(e_) : "-"); fflush(stdout); progress(name); } } while (0)

static void *watchdog(void *arg)
{
	(void)arg;
	for (;;) {
		struct timespec t = { 0, 200000000 };
		nanosleep(&t, 0);
		if (now_ns(CLOCK_MONOTONIC) - __atomic_load_n(&progress_ns, __ATOMIC_SEQ_CST) > 20000000000LL) {
			printf("not ok HUNG: no row finished for 20 s after %s\n", last_row);
			fflush(stdout);
			_exit(99);
		}
	}
	return 0;
}

static int64_t now_ns(clockid_t c)
{
	struct timespec t;
	clock_gettime(c, &t);
	return (int64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}
static struct timespec ns_to_ts(int64_t ns)
{
	struct timespec t = { (time_t)(ns / 1000000000), (long)(ns % 1000000000) };
	return t;
}
static void sleep_ms(int ms)
{
	struct timespec t = ns_to_ts((int64_t)ms * 1000000);
	while (nanosleep(&t, &t) && errno == EINTR) {}
}

/* ---- the Rust std calls, verbatim in shape ------------------------------ */

/* std futex_wait's raw call: absolute CLOCK_MONOTONIC deadline or NULL. */
static long std_futex_wait_raw(volatile uint32_t *f, uint32_t expected, const struct timespec *abs)
{
	return syscall(SYS_futex, f, FUTEX_WAIT_BITSET | FUTEX_PRIVATE_FLAG, expected,
	               abs, (uint32_t *)0, ~0u);
}
/* std futex_wait(): false on timeout, true otherwise. */
static int std_futex_wait(volatile uint32_t *f, uint32_t expected, int64_t timeout_ns)
{
	struct timespec abs, *ap = 0;
	if (timeout_ns >= 0) { abs = ns_to_ts(now_ns(CLOCK_MONOTONIC) + timeout_ns); ap = &abs; }
	for (;;) {
		if (__atomic_load_n(f, __ATOMIC_RELAXED) != expected) return 1;
		long r = std_futex_wait_raw(f, expected, ap);
		if (r < 0 && errno == ETIMEDOUT) return 0;
		if (r < 0 && errno == EINTR) continue;
		return 1;
	}
}
static int std_futex_wake(volatile uint32_t *f)
{
	return syscall(SYS_futex, f, FUTEX_WAKE | FUTEX_PRIVATE_FLAG, 1) > 0;
}
static void std_futex_wake_all(volatile uint32_t *f)
{
	syscall(SYS_futex, f, FUTEX_WAKE | FUTEX_PRIVATE_FLAG, INT_MAX);
}

/* std's futex Mutex (sys/sync/mutex/futex.rs). */
static void std_mutex_lock(volatile uint32_t *f)
{
	uint32_t z = 0;
	if (__atomic_compare_exchange_n(f, &z, 1, 0, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) return;
	/* lock_contended: spin briefly, then mark contended and wait. */
	uint32_t state = __atomic_load_n(f, __ATOMIC_RELAXED);
	for (int i = 0; i < 100 && state == 1; i++) state = __atomic_load_n(f, __ATOMIC_RELAXED);
	if (state == 0) {
		z = 0;
		if (__atomic_compare_exchange_n(f, &z, 1, 0, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) return;
	}
	for (;;) {
		if (state != 2 && __atomic_exchange_n(f, 2, __ATOMIC_ACQUIRE) == 0) return;
		std_futex_wait(f, 2, -1);
		state = __atomic_load_n(f, __ATOMIC_RELAXED);
		for (int i = 0; i < 100 && state == 1; i++) state = __atomic_load_n(f, __ATOMIC_RELAXED);
	}
}
static void std_mutex_unlock(volatile uint32_t *f)
{
	if (__atomic_exchange_n(f, 0, __ATOMIC_RELEASE) == 2) std_futex_wake(f);
}

/* ---- the libc++ calls, verbatim in shape -------------------------------- */

static long cxx_wait_raw(volatile uint32_t *p, uint32_t val, const struct timespec *rel)
{
	return syscall(SYS_futex, p, FUTEX_WAIT_PRIVATE, val, rel, 0, 0);
}
static long cxx_wake_raw(volatile uint32_t *p, int notify_one)
{
	return syscall(SYS_futex, p, FUTEX_WAKE_PRIVATE, notify_one ? 1 : INT_MAX, 0, 0, 0);
}
/* std::atomic<uint32_t>::wait(old): __libcpp_atomic_wait's loop around the
 * 2 s default platform wait. */
static void cxx_atomic_wait(volatile uint32_t *p, uint32_t old)
{
	static const struct timespec dflt = { 2, 0 };
	while (__atomic_load_n(p, __ATOMIC_ACQUIRE) == old) cxx_wait_raw(p, old, &dflt);
}

/* ---- futex: timeouts ----------------------------------------------------- */

static void futex_timeout_rows(void)
{
	volatile uint32_t w = 7;

	/* std: the word already moved: EAGAIN at once. */
	struct timespec far = ns_to_ts(now_ns(CLOCK_MONOTONIC) + 5000000000LL);
	FAILS("futex.std.wait_bitset.mismatch", std_futex_wait_raw(&w, 8, &far), EAGAIN);
	FAILS("futex.cxx.wait.mismatch", cxx_wait_raw(&w, 8, &(struct timespec){ 5, 0 }), EAGAIN);

	/* std: an absolute deadline 50 ms ahead times out after it, not before
	 * and not much after. A relative reading of an absolute timespec waits
	 * for the clock's whole epoch (and the row is killed); an absolute
	 * reading of a relative one times out at once. */
	{
		int64_t t0 = now_ns(CLOCK_MONOTONIC);
		struct timespec abs = ns_to_ts(t0 + 50000000);
		errno = 0;
		long r = std_futex_wait_raw(&w, 7, &abs);
		int e = errno;
		int64_t dt = now_ns(CLOCK_MONOTONIC) - t0;
		ROW("futex.std.wait_bitset.abs_timeout",
		    (WHY("= ret=%ld errno=%s; waited %s", r, ename(e),
		         dt >= 50000000 && dt < 1500000000 ? "50ms..1.5s" : "OUT OF RANGE"),
		     r == -1 && e == ETIMEDOUT && dt >= 50000000 && dt < 1500000000));
	}
	{
		struct timespec past = ns_to_ts(now_ns(CLOCK_MONOTONIC) - 1000000);
		int64_t t0 = now_ns(CLOCK_MONOTONIC);
		errno = 0;
		long r = std_futex_wait_raw(&w, 7, &past);
		int e = errno;
		int64_t dt = now_ns(CLOCK_MONOTONIC) - t0;
		ROW("futex.std.wait_bitset.abs_past",
		    (WHY("= ret=%ld errno=%s; %s", r, ename(e), dt < 500000000 ? "at once" : "LATE"),
		     r == -1 && e == ETIMEDOUT && dt < 500000000));
	}
	/* std: the epoch itself (an absolute 0) is long past. */
	FAILS("futex.std.wait_bitset.abs_zero",
	      std_futex_wait_raw(&w, 7, &(struct timespec){ 0, 0 }), ETIMEDOUT);
	ROW("futex.std.futex_wait.timeout_false", std_futex_wait(&w, 7, 30000000) == 0);
	ROW("futex.std.futex_wait.mismatch_true", std_futex_wait(&w, 6, 30000000) == 1);

	/* libc++: a relative 50 ms. */
	{
		int64_t t0 = now_ns(CLOCK_MONOTONIC);
		errno = 0;
		long r = cxx_wait_raw(&w, 7, &(struct timespec){ 0, 50000000 });
		int e = errno;
		int64_t dt = now_ns(CLOCK_MONOTONIC) - t0;
		ROW("futex.cxx.wait.rel_timeout",
		    (WHY("= ret=%ld errno=%s; waited %s", r, ename(e),
		         dt >= 50000000 && dt < 1500000000 ? "50ms..1.5s" : "OUT OF RANGE"),
		     r == -1 && e == ETIMEDOUT && dt >= 50000000 && dt < 1500000000));
	}
	FAILS("futex.cxx.wait.rel_zero", cxx_wait_raw(&w, 7, &(struct timespec){ 0, 0 }), ETIMEDOUT);

	/* FUTEX_WAIT_BITSET on CLOCK_REALTIME: absolute on that clock. */
	{
		int64_t t0 = now_ns(CLOCK_MONOTONIC);
		struct timespec abs = ns_to_ts(now_ns(CLOCK_REALTIME) + 40000000);
		errno = 0;
		long r = syscall(SYS_futex, &w, FUTEX_WAIT_BITSET | FUTEX_PRIVATE_FLAG | FUTEX_CLOCK_REALTIME,
		                 7, &abs, (uint32_t *)0, ~0u);
		int e = errno;
		int64_t dt = now_ns(CLOCK_MONOTONIC) - t0;
		ROW("futex.wait_bitset.realtime_abs",
		    (WHY("= ret=%ld errno=%s; waited %s", r, ename(e),
		         dt >= 40000000 && dt < 1500000000 ? "40ms..1.5s" : "OUT OF RANGE"),
		     r == -1 && e == ETIMEDOUT && dt >= 40000000 && dt < 1500000000));
	}
	/* Not private: a process is one address space either way. */
	FAILS("futex.wait.shared.rel_timeout",
	      syscall(SYS_futex, &w, FUTEX_WAIT, 7, &(struct timespec){ 0, 10000000 }, 0, 0), ETIMEDOUT);
	FAILS("futex.wait.shared.mismatch", syscall(SYS_futex, &w, FUTEX_WAIT, 1, (void *)0, 0, 0), EAGAIN);
}

/* ---- futex: argument checks ---------------------------------------------- */

static void futex_errno_rows(void)
{
	static volatile uint32_t al[2] = { 7, 7 };
	volatile uint32_t w = 7;
	volatile uint32_t *mis = (volatile uint32_t *)((char *)al + 2);

	FAILS("futex.wait.nsec_1e9", cxx_wait_raw(&w, 7, &(struct timespec){ 0, 1000000000 }), EINVAL);
	FAILS("futex.wait.nsec_neg", cxx_wait_raw(&w, 7, &(struct timespec){ 0, -1 }), EINVAL);
	FAILS("futex.wait.sec_neg", cxx_wait_raw(&w, 7, &(struct timespec){ -1, 0 }), EINVAL);
	/* The timeout is checked before the value. */
	FAILS("futex.wait.bad_ts_before_value", cxx_wait_raw(&w, 8, &(struct timespec){ 0, 1000000000 }), EINVAL);
	FAILS("futex.wait_bitset.sec_neg", std_futex_wait_raw(&w, 7, &(struct timespec){ -1, 0 }), EINVAL);
	FAILS("futex.wait_bitset.bitset_zero",
	      syscall(SYS_futex, &w, FUTEX_WAIT_BITSET | FUTEX_PRIVATE_FLAG, 7, (void *)0, (uint32_t *)0, 0u), EINVAL);
	FAILS("futex.wait.misaligned", cxx_wait_raw(mis, 7, &(struct timespec){ 0, 1000000 }), EINVAL);
	FAILS("futex.wake.misaligned", syscall(SYS_futex, mis, FUTEX_WAKE_PRIVATE, 1), EINVAL);
	FAILS("futex.wait.null", cxx_wait_raw((volatile uint32_t *)0, 0, &(struct timespec){ 0, 1000000 }), EFAULT);
	/* FUTEX_CLOCK_REALTIME is refused on an operation that does not take an
	 * absolute timeout, after the timeout itself was checked. */
	FAILS("futex.wait.clock_realtime",
	      syscall(SYS_futex, &w, FUTEX_WAIT_PRIVATE | FUTEX_CLOCK_REALTIME, 7, &(struct timespec){ 0, 1000000 }, 0, 0),
	      ENOSYS);
	FAILS("futex.wake.clock_realtime", syscall(SYS_futex, &w, FUTEX_WAKE_PRIVATE | FUTEX_CLOCK_REALTIME, 1), ENOSYS);
	FAILS("futex.wait.clock_realtime.bad_ts",
	      syscall(SYS_futex, &w, FUTEX_WAIT_PRIVATE | FUTEX_CLOCK_REALTIME, 7, &(struct timespec){ 0, -1 }, 0, 0),
	      EINVAL);
	FAILS("futex.op.FUTEX_FD", syscall(SYS_futex, &w, 2 /* FUTEX_FD, removed in 2.6.26 */, 0), ENOSYS);
	FAILS("futex.op.99", syscall(SYS_futex, &w, 99, 0), ENOSYS);
	FAILS("futex.op.high_bit", syscall(SYS_futex, &w, FUTEX_WAKE | 0x1000, 1), ENOSYS);

	/* Wakes with nobody waiting. */
	RETURNS("futex.std.futex_wake.none", std_futex_wake(&w), 0);
	RETURNS("futex.cxx.wake_one.none", cxx_wake_raw(&w, 1), 0);
	RETURNS("futex.cxx.wake_all.none", cxx_wake_raw(&w, 0), 0);
	RETURNS("futex.wake.private.null", syscall(SYS_futex, (uint32_t *)0, FUTEX_WAKE_PRIVATE, 1), 0);

	/* The operations this provider does not implement. Linux has them. */
	uint32_t w2 = 0;
	UNIMPL("futex.unimpl.WAKE_BITSET",
	       syscall(SYS_futex, &w, FUTEX_WAKE_BITSET_PRIVATE, 1, (void *)0, (uint32_t *)0, ~0u));
	UNIMPL("futex.unimpl.REQUEUE", syscall(SYS_futex, &w, FUTEX_REQUEUE_PRIVATE, 1, 1UL, &w2));
	UNIMPL("futex.unimpl.CMP_REQUEUE", syscall(SYS_futex, &w, FUTEX_CMP_REQUEUE_PRIVATE, 1, 1UL, &w2, 7));
	UNIMPL("futex.unimpl.WAKE_OP", syscall(SYS_futex, &w, FUTEX_WAKE_OP_PRIVATE, 1, 1UL, &w2, 0));
	UNIMPL("futex.unimpl.TRYLOCK_PI", syscall(SYS_futex, &w2, FUTEX_TRYLOCK_PI_PRIVATE));
	UNIMPL("futex.unimpl.UNLOCK_PI", syscall(SYS_futex, &w2, FUTEX_UNLOCK_PI_PRIVATE));
}

/* ---- futex: waits that are woken ----------------------------------------- */

struct waiter {
	volatile uint32_t *word;
	uint32_t val;
	int mode; /* 0 std (no timeout), 1 std (5 s deadline), 2 libc++ raw (5 s), 3 one raw std wait */
	volatile int ready;
	long ret;
	int err;
	int64_t waited;
};

static void *waiter_main(void *arg)
{
	struct waiter *wt = arg;
	int64_t t0 = now_ns(CLOCK_MONOTONIC);
	__atomic_store_n(&wt->ready, 1, __ATOMIC_SEQ_CST);
	errno = 0;
	switch (wt->mode) {
	case 0: wt->ret = std_futex_wait(wt->word, wt->val, -1); break;
	case 1: wt->ret = std_futex_wait(wt->word, wt->val, 5000000000LL); break;
	case 2: wt->ret = cxx_wait_raw(wt->word, wt->val, &(struct timespec){ 5, 0 }); break;
	case 3: wt->ret = std_futex_wait_raw(wt->word, wt->val, 0); break;
	}
	wt->err = errno;
	wt->waited = now_ns(CLOCK_MONOTONIC) - t0;
	return 0;
}

/* Start n waiters and give them time to park. */
static int start_waiters(pthread_t *t, struct waiter *w, int n)
{
	for (int i = 0; i < n; i++)
		if (pthread_create(&t[i], 0, waiter_main, &w[i])) return 0;
	for (int i = 0; i < n; i++)
		while (!__atomic_load_n(&w[i].ready, __ATOMIC_SEQ_CST)) sleep_ms(1);
	sleep_ms(300);
	return 1;
}

static void futex_wake_rows(void)
{
	pthread_t t[3];
	/* std: one waiter, no timeout; the word moves, futex_wake says it woke one. */
	{
		volatile uint32_t word = 0;
		struct waiter w = { &word, 0, 0 };
		int ok = start_waiters(t, &w, 1);
		__atomic_store_n(&word, 1, __ATOMIC_SEQ_CST);
		int woke = std_futex_wake(&word);
		pthread_join(t[0], 0);
		ROW("futex.std.futex_wake.one", (WHY("= %d", woke), ok && woke == 1 && w.ret == 1));
		RETURNS("futex.std.futex_wake.after", std_futex_wake(&word), 0);
	}
	/* std: a waiter with a 5 s deadline is woken well before it. */
	{
		volatile uint32_t word = 0;
		struct waiter w = { &word, 0, 1 };
		int ok = start_waiters(t, &w, 1);
		__atomic_store_n(&word, 1, __ATOMIC_SEQ_CST);
		std_futex_wake(&word);
		pthread_join(t[0], 0);
		ROW("futex.std.timed_wait.woken", (WHY("= %ld; %s", w.ret, w.waited < 4000000000LL ? "before deadline" : "AT DEADLINE"),
		    ok && w.ret == 1 && w.waited < 4000000000LL));
	}
	/* std: futex_wake_all releases every waiter. */
	{
		volatile uint32_t word = 0;
		struct waiter w[3] = { { &word, 0, 0 }, { &word, 0, 0 }, { &word, 0, 0 } };
		int ok = start_waiters(t, w, 3);
		__atomic_store_n(&word, 1, __ATOMIC_SEQ_CST);
		std_futex_wake_all(&word);
		for (int i = 0; i < 3; i++) pthread_join(t[i], 0);
		ROW("futex.std.futex_wake_all", ok && w[0].ret == 1 && w[1].ret == 1 && w[2].ret == 1);
	}
	/* The wake count, exactly: three one-shot waiters on an unchanged word.
	 * FUTEX_WAKE of 0 still wakes one (the kernel compares after waking),
	 * then 1 wakes one, then INT_MAX wakes the last. */
	{
		volatile uint32_t word = 5;
		struct waiter w[3] = { { &word, 5, 3 }, { &word, 5, 3 }, { &word, 5, 3 } };
		int ok = start_waiters(t, w, 3);
		long a = syscall(SYS_futex, &word, FUTEX_WAKE_PRIVATE, 0);
		long b = syscall(SYS_futex, &word, FUTEX_WAKE_PRIVATE, 1);
		long c = syscall(SYS_futex, &word, FUTEX_WAKE_PRIVATE, INT_MAX);
		for (int i = 0; i < 3; i++) pthread_join(t[i], 0);
		ROW("futex.wake.counts", (WHY("= %ld %ld %ld", a, b, c),
		    ok && a == 1 && b == 1 && c == 1 && !w[0].ret && !w[1].ret && !w[2].ret));
	}
	/* libc++: notify_all on two raw waiters returns 2; each wait returns 0. */
	{
		volatile uint32_t word = 0;
		struct waiter w[2] = { { &word, 0, 2 }, { &word, 0, 2 } };
		int ok = start_waiters(t, w, 2);
		__atomic_store_n(&word, 1, __ATOMIC_SEQ_CST);
		long n = cxx_wake_raw(&word, 0);
		for (int i = 0; i < 2; i++) pthread_join(t[i], 0);
		ROW("futex.cxx.notify_all", (WHY("= %ld", n),
		    ok && n == 2 && w[0].ret == 0 && w[1].ret == 0 && w[0].waited < 4000000000LL));
	}
}

/* ---- futex: under load --------------------------------------------------- */

#define PINGPONG_ROUNDS 2000
struct pp { volatile uint32_t turn; int cxx; };

static void pp_wait_for(struct pp *p, uint32_t mine)
{
	for (;;) {
		uint32_t v = __atomic_load_n(&p->turn, __ATOMIC_ACQUIRE);
		if (v == mine) return;
		if (p->cxx) cxx_atomic_wait(&p->turn, v);
		else std_futex_wait(&p->turn, v, -1);
	}
}
static void pp_hand(struct pp *p, uint32_t next)
{
	__atomic_store_n(&p->turn, next, __ATOMIC_RELEASE);
	if (p->cxx) cxx_wake_raw(&p->turn, 1);
	else std_futex_wake(&p->turn);
}
static void *pp_peer(void *arg)
{
	struct pp *p = arg;
	for (uint32_t i = 0; i < PINGPONG_ROUNDS; i++) {
		pp_wait_for(p, 2 * i + 1);
		pp_hand(p, 2 * i + 2);
	}
	return 0;
}
static int pingpong(int cxx)
{
	struct pp p = { 0, cxx };
	pthread_t t;
	if (pthread_create(&t, 0, pp_peer, &p)) return 0;
	for (uint32_t i = 0; i < PINGPONG_ROUNDS; i++) {
		pp_wait_for(&p, 2 * i);
		pp_hand(&p, 2 * i + 1);
	}
	pp_wait_for(&p, 2 * PINGPONG_ROUNDS);
	pthread_join(t, 0);
	return 1;
}

#define MUTEX_THREADS 4
#define MUTEX_ITERS 2000
static volatile uint32_t std_mutex;
static long mutex_counter;
static void *mutex_worker(void *arg)
{
	(void)arg;
	for (int i = 0; i < MUTEX_ITERS; i++) {
		std_mutex_lock(&std_mutex);
		long c = mutex_counter;
		if ((i & 63) == 0) sched_yield();
		mutex_counter = c + 1;
		std_mutex_unlock(&std_mutex);
	}
	return 0;
}

static void futex_load_rows(void)
{
	ROW("futex.std.pingpong", pingpong(0));
	ROW("futex.cxx.pingpong", pingpong(1));
	pthread_t t[MUTEX_THREADS];
	int ok = 1;
	for (int i = 0; i < MUTEX_THREADS; i++) ok &= !pthread_create(&t[i], 0, mutex_worker, 0);
	for (int i = 0; i < MUTEX_THREADS; i++) pthread_join(t[i], 0);
	ROW("futex.std.mutex", (WHY("= %ld", mutex_counter),
	    ok && mutex_counter == MUTEX_THREADS * MUTEX_ITERS && std_mutex == 0));
}

/* ---- gettid -------------------------------------------------------------- */

static void *tid_thread(void *arg)
{
	*(long *)arg = syscall(SYS_gettid);
	return 0;
}
static void gettid_rows(void)
{
	ROW("gettid.main_is_pid", syscall(SYS_gettid) == getpid());
	ROW("gettid.libc_matches", gettid() == syscall(SYS_gettid));
	long a = 0, b = 0;
	pthread_t t1, t2;
	pthread_create(&t1, 0, tid_thread, &a);
	pthread_create(&t2, 0, tid_thread, &b);
	pthread_join(t1, 0);
	pthread_join(t2, 0);
	ROW("gettid.threads_distinct", a > 0 && b > 0 && a != b && a != getpid() && b != getpid());
}

/* ---- getrandom ----------------------------------------------------------- */

static void getrandom_rows(void)
{
	unsigned char b1[32] = { 0 }, b2[32] = { 0 };
	/* The length is a size_t, and is passed as one. Under the wasm C ABI a
	 * variadic int is 4 bytes, so on wasm64 a bare `16` is misread (the
	 * callee reads 8); on Linux registers hide that. */
	RETURNS("getrandom.flags_0", syscall(SYS_getrandom, b1, sizeof b1, 0), 32);
	RETURNS("getrandom.nonblock", syscall(SYS_getrandom, b2, sizeof b2, GRND_NONBLOCK), 32);
	RETURNS("getrandom.random", syscall(SYS_getrandom, b2, (size_t)16, GRND_RANDOM), 16);
	RETURNS("getrandom.insecure", syscall(SYS_getrandom, b2, (size_t)16, GRND_INSECURE), 16);
	RETURNS("getrandom.len_0", syscall(SYS_getrandom, b2, (size_t)0, 0), 0);
	ROW("getrandom.filled", memcmp(b1, b2, 16) != 0);
	FAILS("getrandom.bad_flag", syscall(SYS_getrandom, b2, (size_t)16, 0x80), EINVAL);
	FAILS("getrandom.insecure_random", syscall(SYS_getrandom, b2, (size_t)16, GRND_INSECURE | GRND_RANDOM), EINVAL);
	FAILS("getrandom.libc.bad_flag", getrandom(b2, 16, 0x80), EINVAL);
}

/* ---- statx --------------------------------------------------------------- */

static char path_a[512], path_b[512], path_dir[512], path_lnk[512];

static int write_file(const char *p, const char *s)
{
	int fd = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0644);
	if (fd < 0) return -1;
	ssize_t n = write(fd, s, strlen(s));
	close(fd);
	return n == (ssize_t)strlen(s) ? 0 : -1;
}
static int read_file(const char *p, char *buf, size_t n)
{
	int fd = open(p, O_RDONLY);
	if (fd < 0) return -1;
	ssize_t r = read(fd, buf, n - 1);
	close(fd);
	if (r < 0) return -1;
	buf[r] = 0;
	return (int)r;
}

static void statx_rows(void)
{
	struct statx sx;
	struct stat st;
	memset(&sx, 0xa5, sizeof sx);
	long r = syscall(SYS_statx, AT_FDCWD, path_a, 0, STATX_BASIC_STATS, &sx);
	int sr = stat(path_a, &st);
	ROW("statx.path",
	    (WHY("= ret=%ld", r), r == 0 && sr == 0
	     && (sx.stx_mask & STATX_BASIC_STATS) == STATX_BASIC_STATS
	     && S_ISREG(sx.stx_mode) && sx.stx_size == 24 && sx.stx_ino == (uint64_t)st.st_ino
	     && sx.stx_nlink == 1 && (sx.stx_mode & 0777) == (st.st_mode & 0777)
	     && sx.stx_mtime.tv_sec == st.st_mtim.tv_sec && sx.stx_uid == st.st_uid));
	int fd = open(path_a, O_RDONLY);
	memset(&sx, 0, sizeof sx);
	/* Rust std's fstat: statx(fd, "", AT_EMPTY_PATH | AT_STATX_SYNC_AS_STAT, ...) */
	r = syscall(SYS_statx, fd, "", AT_EMPTY_PATH | AT_STATX_SYNC_AS_STAT, STATX_BASIC_STATS | STATX_BTIME, &sx);
	ROW("statx.empty_path_fd", (WHY("= ret=%ld", r), r == 0 && sx.stx_ino == (uint64_t)st.st_ino && sx.stx_size == 24));
	close(fd);
	memset(&sx, 0, sizeof sx);
	r = syscall(SYS_statx, AT_FDCWD, path_dir, 0, STATX_TYPE, &sx);
	ROW("statx.dir", r == 0 && S_ISDIR(sx.stx_mode));
	memset(&sx, 0, sizeof sx);
	r = syscall(SYS_statx, AT_FDCWD, path_lnk, AT_SYMLINK_NOFOLLOW, STATX_BASIC_STATS, &sx);
	ROW("statx.nofollow", (WHY("= ret=%ld", r), r == 0 && S_ISLNK(sx.stx_mode)));
	memset(&sx, 0, sizeof sx);
	r = syscall(SYS_statx, AT_FDCWD, path_lnk, 0, STATX_BASIC_STATS, &sx);
	ROW("statx.follow", (WHY("= ret=%ld", r), r == 0 && S_ISREG(sx.stx_mode) && sx.stx_size == 24));
	/* libc's statx() is the same code. */
	memset(&sx, 0, sizeof sx);
	ROW("statx.libc", statx(AT_FDCWD, path_a, 0, STATX_SIZE, &sx) == 0 && sx.stx_size == 24);

	char missing[600];
	snprintf(missing, sizeof missing, "%s/missing", scratch);
	FAILS("statx.enoent", syscall(SYS_statx, AT_FDCWD, missing, 0, STATX_BASIC_STATS, &sx), ENOENT);
	FAILS("statx.empty_no_flag", syscall(SYS_statx, AT_FDCWD, "", 0, STATX_BASIC_STATS, &sx), ENOENT);
	FAILS("statx.bad_flag", syscall(SYS_statx, AT_FDCWD, path_a, 0x10000, STATX_BASIC_STATS, &sx), EINVAL);
	FAILS("statx.sync_both", syscall(SYS_statx, AT_FDCWD, path_a, AT_STATX_SYNC_TYPE, STATX_BASIC_STATS, &sx), EINVAL);
	FAILS("statx.reserved_mask", syscall(SYS_statx, AT_FDCWD, path_a, 0, STATX__RESERVED, &sx), EINVAL);
	/* Rust std's availability probe. */
	FAILS("statx.rust_probe", syscall(SYS_statx, 0, (char *)0, 0, STATX_BASIC_STATS | STATX_BTIME, (void *)0), EFAULT);
	FAILS("statx.null_buf", syscall(SYS_statx, AT_FDCWD, path_a, 0, STATX_BASIC_STATS, (void *)0), EFAULT);
	FAILS("statx.empty_path_badfd", syscall(SYS_statx, 9999, "", AT_EMPTY_PATH, STATX_BASIC_STATS, &sx), EBADF);
}

/* ---- copy_file_range and sendfile ---------------------------------------- */

static off_t pos(int fd) { return lseek(fd, 0, SEEK_CUR); }

static void copy_rows(void)
{
	char buf[64];
	int in = open(path_a, O_RDONLY);
	int out = open(path_b, O_RDWR | O_CREAT | O_TRUNC, 0644);

	/* NULL offsets: copy from, and advance, both file positions. */
	long r = syscall(SYS_copy_file_range, in, (off_t *)0, out, (off_t *)0, (size_t)100, 0u);
	ROW("copy_file_range.null_offsets",
	    (WHY("= ret=%ld", r), r == 24 && pos(in) == 24 && pos(out) == 24
	     && read_file(path_b, buf, sizeof buf) == 24 && !strcmp(buf, "hello world 0123456789\n\n")));
	/* At the source's EOF: 0. */
	RETURNS("copy_file_range.eof", syscall(SYS_copy_file_range, in, (off_t *)0, out, (off_t *)0, (size_t)10, 0u), 0);
	/* Explicit offsets: advanced; the file positions stay. */
	off_t oi = 6, oo = 0;
	lseek(in, 3, SEEK_SET);
	lseek(out, 1, SEEK_SET);
	r = syscall(SYS_copy_file_range, in, &oi, out, &oo, (size_t)5, 0u);
	ROW("copy_file_range.offsets",
	    (WHY("= ret=%ld", r), r == 5 && oi == 11 && oo == 5 && pos(in) == 3 && pos(out) == 1
	     && read_file(path_b, buf, sizeof buf) == 24 && !strncmp(buf, "world world", 11)));
	ROW("copy_file_range.libc", copy_file_range(in, &(off_t){ 0 }, out, &(off_t){ 0 }, 5, 0) == 5);

	FAILS("copy_file_range.flags", syscall(SYS_copy_file_range, in, (off_t *)0, out, (off_t *)0, (size_t)5, 1u), EINVAL);
	FAILS("copy_file_range.badfd", syscall(SYS_copy_file_range, 9999, (off_t *)0, out, (off_t *)0, (size_t)5, 0u), EBADF);
	int dir = open(path_dir, O_RDONLY | O_DIRECTORY);
	FAILS("copy_file_range.dir", syscall(SYS_copy_file_range, dir, (off_t *)0, out, (off_t *)0, (size_t)5, 0u), EISDIR);
	close(dir);
	int pfd[2];
	if (pipe(pfd) == 0) {
		FAILS("copy_file_range.pipe_out", syscall(SYS_copy_file_range, in, &(off_t){ 0 }, pfd[1], (off_t *)0, (size_t)5, 0u), EINVAL);
		close(pfd[0]);
		close(pfd[1]);
	}
	int ro = open(path_b, O_RDONLY);
	FAILS("copy_file_range.out_rdonly", syscall(SYS_copy_file_range, in, &(off_t){ 0 }, ro, &(off_t){ 0 }, (size_t)5, 0u), EBADF);
	int wo = open(path_a, O_WRONLY);
	FAILS("copy_file_range.in_wronly", syscall(SYS_copy_file_range, wo, &(off_t){ 0 }, out, &(off_t){ 0 }, (size_t)5, 0u), EBADF);
	int ap = open(path_b, O_WRONLY | O_APPEND);
	FAILS("copy_file_range.out_append", syscall(SYS_copy_file_range, in, &(off_t){ 0 }, ap, (off_t *)0, (size_t)5, 0u), EBADF);
	close(ro);
	close(wo);
	close(ap);
	/* One file: overlapping ranges are refused, disjoint ones copy. */
	off_t a = 0, b = 2;
	FAILS("copy_file_range.same_overlap", syscall(SYS_copy_file_range, out, &a, out, &b, (size_t)5, 0u), EINVAL);
	a = 0, b = 12;
	RETURNS("copy_file_range.same_disjoint", syscall(SYS_copy_file_range, out, &a, out, &b, (size_t)5, 0u), 5);
	/* A negative offset wraps the kernel's unsigned end check first. */
	FAILS("copy_file_range.neg_offset", syscall(SYS_copy_file_range, in, &(off_t){ -1 }, out, &(off_t){ 0 }, (size_t)5, 0u), EOVERFLOW);

	/* sendfile: file to file. */
	close(out);
	out = open(path_b, O_RDWR | O_CREAT | O_TRUNC, 0644);
	off_t so = 6;
	lseek(in, 2, SEEK_SET);
	r = syscall(SC_SYS_SENDFILE, out, in, &so, (size_t)5);
	ROW("sendfile.offset",
	    (WHY("= ret=%ld", r), r == 5 && so == 11 && pos(in) == 2 && pos(out) == 5
	     && read_file(path_b, buf, sizeof buf) == 5 && !strcmp(buf, "world")));
	r = syscall(SC_SYS_SENDFILE, out, in, (off_t *)0, (size_t)4);
	ROW("sendfile.null_offset", (WHY("= ret=%ld", r), r == 4 && pos(in) == 6 && pos(out) == 9
	    && read_file(path_b, buf, sizeof buf) == 9 && !strcmp(buf, "worldllo ")));
	RETURNS("sendfile.count_0", syscall(SC_SYS_SENDFILE, out, in, (off_t *)0, (size_t)0), 0);
	FAILS("sendfile.badfd_in", syscall(SC_SYS_SENDFILE, out, 9999, (off_t *)0, (size_t)4), EBADF);
	FAILS("sendfile.badfd_out", syscall(SC_SYS_SENDFILE, 9999, in, (off_t *)0, (size_t)4), EBADF);
	FAILS("sendfile.neg_offset", syscall(SC_SYS_SENDFILE, out, in, &(off_t){ -1 }, (size_t)4), EINVAL);
	ROW("sendfile.libc", sendfile(out, in, &(off_t){ 0 }, 3) == 3);
	close(in);
	close(out);
}

/* ---- numbers syscall() does not implement --------------------------------- */

static void unimpl_rows(void)
{
	FAILS("nr.minus_1", syscall(-1), ENOSYS);
	FAILS("nr.100000", syscall(100000), ENOSYS);
	FAILS("nr.LONG_MAX", syscall(LONG_MAX), ENOSYS);
#if __SIZEOF_POINTER__ == 8
	/* 422 is futex_time64, a 32-bit-only number: absent on 64-bit Linux. */
	FAILS("nr.422_on_64bit", syscall(422, 0, 0, 0), ENOSYS);
#endif
	UNIMPL("nr.io_uring_setup", syscall(SYS_io_uring_setup, 0, (void *)0));
	UNIMPL("nr.bpf", syscall(SYS_bpf, -1, (void *)0, 0));
	UNIMPL("nr.perf_event_open", syscall(SYS_perf_event_open, (void *)0, 0, -1, -1, 0));
	UNIMPL("nr.membarrier", syscall(SYS_membarrier, 0, 0, 0));
	UNIMPL("nr.pidfd_open", syscall(SYS_pidfd_open, getpid(), 0));
}

/* ---- firebox#B67: every number whose call the libc has ------------------- */

/* The calls a consumer makes by number, each in the convention of the
 * kernel's own call, which is where it differs from the libc function's:
 * libuv closes every descriptor with syscall(SYS_close); the kernel's getcwd
 * returns a length, getpriority 20 - nice, sched_getaffinity a byte count;
 * rt_sig* take the 8-byte kernel sigset and refuse another size; openat
 * reads its mode only with O_CREAT; preadv splits pos into (lo, hi); ppoll
 * writes the time left back; a NULL utimensat path is futimens; tgkill of a
 * tid that does not exist is ESRCH. */
static void dispatch_rows(void)
{
	char path[512], buf[64];
	snprintf(path, sizeof path, "%s/b67", scratch);
	int fd = open(path, O_CREAT | O_RDWR | O_TRUNC, 0644);
	RETURNS("b67.write", syscall(SYS_write, fd, "hello world", (size_t)11), 11);
	RETURNS("b67.lseek_libc", lseek(fd, 0, SEEK_SET), 0);
	RETURNS("b67.read", syscall(SYS_read, fd, buf, (size_t)5), 5);
	int d = (int)syscall(SYS_dup, fd);
	ROW("b67.dup", (WHY("= %d", d), d > 2));
	RETURNS("b67.close", syscall(SYS_close, d), 0);
	FAILS("b67.close_again", syscall(SYS_close, d), EBADF);
	FAILS("b67.close_badf", syscall(SYS_close, -1), EBADF);
	struct iovec iv = { buf, 5 };
	ROW("b67.preadv_pos", syscall(SYS_preadv, fd, &iv, 1, 6L, 0L) == 5 && !memcmp(buf, "world", 5));
	char pc[] = "b67c", pathc[600];
	snprintf(pathc, sizeof pathc, "%s/%s", scratch, pc);
	mode_t old = umask(022);
	int c = (int)syscall(SYS_openat, AT_FDCWD, pathc, O_CREAT | O_WRONLY | O_EXCL, 0640);
	struct stat st;
	ROW("b67.openat_mode", (WHY("= %d", c), c >= 0 && !stat(pathc, &st) && (st.st_mode & 0777) == 0640));
	umask(old);
	close(c);
#ifdef SYS_fcntl64
	long fn = SYS_fcntl64;
#else
	long fn = SYS_fcntl;
#endif
	int fl = (int)syscall(fn, fd, F_GETFL);
	ROW("b67.fcntl_getfl", (WHY("= %#x", fl), fl >= 0 && (fl & O_ACCMODE) == O_RDWR));
	char cwd[PATH_MAX];
	long n = syscall(SYS_getcwd, cwd, sizeof cwd);
	ROW("b67.getcwd_length", (WHY("= %ld", n), n == (long)strlen(cwd) + 1));
	errno = 0;
	int nice = getpriority(PRIO_PROCESS, 0);
	n = syscall(SYS_getpriority, PRIO_PROCESS, 0);
	ROW("b67.getpriority_20_minus_nice", (WHY("= %ld nice=%d", n, nice), n == 20 - nice));
	unsigned long mask[16] = { 0 };
	n = syscall(SYS_sched_getaffinity, 0, sizeof mask, mask);
	ROW("b67.sched_getaffinity_bytes", (WHY("= %ld", n), n > 0 && n % sizeof(long) == 0 && (mask[0] & 1)));
	uint64_t kset = 0;
	RETURNS("b67.rt_sigprocmask", syscall(SYS_rt_sigprocmask, SIG_BLOCK, (void *)0, &kset, (size_t)8), 0);
	FAILS("b67.rt_sigprocmask_size", syscall(SYS_rt_sigprocmask, SIG_BLOCK, (void *)0, &kset, (size_t)128), EINVAL);
	RETURNS("b67.getpid", syscall(SYS_getpid), getpid());
	RETURNS("b67.getppid", syscall(SYS_getppid), getppid());
	RETURNS("b67.getuid", syscall(SYS_getuid), getuid());
	RETURNS("b67.sched_yield", syscall(SYS_sched_yield), 0);
	RETURNS("b67.tgkill_self_0", syscall(SYS_tgkill, getpid(), syscall(SYS_gettid), 0), 0);
	FAILS("b67.tgkill_no_such_tid", syscall(SYS_tgkill, getpid(), 999999, 0), ESRCH);
	struct timespec tn[2] = { { 1, 0 }, { 2, 0 } };
#ifdef SYS_utimensat_time64
	long un = SYS_utimensat_time64;
#else
	long un = SYS_utimensat;
#endif
	RETURNS("b67.utimensat_null_path", syscall(un, fd, (char *)0, tn, 0), 0);
	ROW("b67.utimensat_null_path_effect", !fstat(fd, &st) && st.st_mtime == 2);
	int p[2];
	RETURNS("b67.pipe2", syscall(SYS_pipe2, p, O_CLOEXEC), 0);
	struct pollfd pf = { p[0], POLLIN, 0 };
	struct timespec to = { 0, 20000000 };
#ifdef SYS_ppoll_time64
	long pn = SYS_ppoll_time64;
#else
	long pn = SYS_ppoll;
#endif
	RETURNS("b67.ppoll_timeout", syscall(pn, &pf, 1, &to, (void *)0, (size_t)8), 0);
	ROW("b67.ppoll_time_left", (WHY("= {%lld, %ld}", (long long)to.tv_sec, to.tv_nsec), to.tv_sec == 0 && to.tv_nsec < 20000000));
	int iarg = -1;
	write(p[1], "abc", 3);
	RETURNS("b67.ioctl_fionread", syscall(SYS_ioctl, p[0], FIONREAD, &iarg), 0);
	ROW("b67.ioctl_fionread_value", (WHY("= %d", iarg), iarg == 3));
	RETURNS("b67.close_range", syscall(SYS_close_range, 1000000, 1000000, 0), 0);
	RETURNS("b67.close_range_cloexec", syscall(SYS_close_range, p[0], p[1], 4 /* CLOSE_RANGE_CLOEXEC */), 0);
	RETURNS("b67.close_range_close", syscall(SYS_close_range, p[0], p[1], 0), 0);
	FAILS("b67.close_range_closed", fcntl(p[0], F_GETFD), EBADF);
	FAILS("b67.close_range_order", syscall(SYS_close_range, 5, 1, 0), EINVAL);
	int dfd = open(scratch, O_RDONLY | O_DIRECTORY);
	char dbuf[4096];
	n = syscall(SYS_getdents64, dfd, dbuf, sizeof dbuf);
	int found = 0;
	for (long off = 0; off < n;) {
		unsigned short reclen;
		memcpy(&reclen, dbuf + off + 16, sizeof reclen);
		if (!strcmp(dbuf + off + 19, "b67")) found = 1;
		if (!reclen) break;
		off += reclen;
	}
	ROW("b67.getdents64_linux_dirent64", (WHY("= %ld", n), n > 0 && found));
	close(dfd);
	close(fd);
}

/* ---- the SYS lane: argument checks Linux makes before it acts ------------- */

/* Each row is the raw number, whose answer is the libc function's: a check
 * the function skipped was a false success (pipe2, socketpair), a wrong errno
 * (fcntl, ioctl) or a trap (ppoll) at both. mprotect is the one where the raw
 * call and musl's function differ on Linux too: musl rounds the start down. */
static void sys_rows(void)
{
	int p[2] = { -1, -1 };
	FAILS("sys.pipe2_bad_flag", syscall(SYS_pipe2, p, 0x1), EINVAL);
	ROW("sys.pipe2_bad_flag_no_pipe", (WHY("= {%d, %d}", p[0], p[1]), p[0] == -1 && p[1] == -1));
	FAILS("sys.pipe2_null", syscall(SYS_pipe2, (int *)0, 0), EFAULT);
	pipe(p);
	RETURNS("sys.ioctl_fioclex", syscall(SYS_ioctl, p[0], FIOCLEX), 0);
	ROW("sys.ioctl_fioclex_effect", fcntl(p[0], F_GETFD) == FD_CLOEXEC);
	RETURNS("sys.ioctl_fionclex", syscall(SYS_ioctl, p[0], FIONCLEX), 0);
	ROW("sys.ioctl_fionclex_effect", fcntl(p[0], F_GETFD) == 0);
	FAILS("sys.ioctl_fioclex_badf", syscall(SYS_ioctl, -1, FIOCLEX), EBADF);
#ifdef SYS_fcntl64
	long fn = SYS_fcntl64;
#else
	long fn = SYS_fcntl;
#endif
	struct rlimit rl;
	getrlimit(RLIMIT_NOFILE, &rl);
	FAILS("sys.fcntl_dupfd_negative", syscall(fn, p[0], F_DUPFD, -1), EINVAL);
	FAILS("sys.fcntl_dupfd_at_rlimit", syscall(fn, p[0], F_DUPFD, (int)rl.rlim_cur), EINVAL);
	FAILS("sys.fcntl_dupfd_badf_first", syscall(fn, 9999, F_DUPFD, -1), EBADF);
	struct pollfd pf = { p[0], POLLIN, 0 };
	struct timespec z = { 0, 0 };
#ifdef SYS_ppoll_time64
	long pn = SYS_ppoll_time64;
#else
	long pn = SYS_ppoll;
#endif
	FAILS("sys.ppoll_nfds_over_rlimit", syscall(pn, &pf, (unsigned long)rl.rlim_cur + 1, &z, (void *)0, (size_t)8), EINVAL);
	FAILS("sys.ppoll_nfds_int_max", syscall(pn, &pf, 0x7fffffffUL, &z, (void *)0, (size_t)8), EINVAL);
	close(p[0]);
	close(p[1]);
	int sv[2];
	FAILS("sys.socketpair_inet", syscall(SYS_socketpair, AF_INET, SOCK_STREAM, 0, sv), EOPNOTSUPP);
	FAILS("sys.socketpair_inet6", syscall(SYS_socketpair, AF_INET6, SOCK_DGRAM, 0, sv), EOPNOTSUPP);
	long pg = sysconf(_SC_PAGESIZE);
	char *m = mmap(0, (size_t)pg * 2, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	FAILS("sys.mprotect_unaligned", syscall(SYS_mprotect, m + 1, (size_t)pg, PROT_READ), EINVAL);
	RETURNS("sys.mprotect_libc_rounds_down", mprotect(m + 1, (size_t)pg, PROT_READ), 0);
	munmap(m, (size_t)pg * 2);
}

/* ---- getauxval (a libc function, not a number) ---------------------------- */

static void auxv_rows(void)
{
	errno = 0;
	unsigned long v = getauxval(AT_PAGESZ);
	ROW("auxv.PAGESZ", (WHY("= %lu", v), errno == 0 && v == (unsigned long)sysconf(_SC_PAGESIZE)));
	errno = 0;
	v = getauxval(AT_CLKTCK);
	ROW("auxv.CLKTCK", (WHY("= %lu", v), errno == 0 && v == (unsigned long)sysconf(_SC_CLK_TCK)));
	errno = 0;
	ROW("auxv.SECURE", getauxval(AT_SECURE) == 0 && errno == 0);
	errno = 0;
	ROW("auxv.FLAGS", getauxval(AT_FLAGS) == 0 && errno == 0);
	errno = 0;
	ROW("auxv.UID", getauxval(AT_UID) == getuid() && getauxval(AT_EUID) == geteuid()
	    && getauxval(AT_GID) == getgid() && getauxval(AT_EGID) == getegid() && errno == 0);
	errno = 0;
	v = getauxval(AT_RANDOM);
	ROW("auxv.RANDOM", v != 0 && errno == 0 && getauxval(AT_RANDOM) == v);
	errno = 0;
	(void)getauxval(AT_HWCAP);
	ROW("auxv.HWCAP_present", errno == 0);
	errno = 0;
	ROW("auxv.unknown", getauxval(9999) == 0 && errno == ENOENT);
	errno = 0;
	ROW("auxv.NULL", getauxval(AT_NULL) == 0 && errno == ENOENT);
	/* Presence of the rest, for the record: an ELF loader supplies these,
	 * and a wasm process has none (see getauxval.c). */
	static const struct { unsigned long t; const char *n; } info[] = {
		{ AT_PHDR, "PHDR" }, { AT_PHENT, "PHENT" }, { AT_PHNUM, "PHNUM" }, { AT_BASE, "BASE" },
		{ AT_ENTRY, "ENTRY" }, { AT_SYSINFO_EHDR, "SYSINFO_EHDR" }, { AT_EXECFN, "EXECFN" },
		{ AT_PLATFORM, "PLATFORM" }, { AT_HWCAP2, "HWCAP2" }, { 51, "MINSIGSTKSZ" },
	};
	for (size_t i = 0; i < sizeof info / sizeof info[0]; i++) {
		errno = 0;
		(void)getauxval(info[i].t);
		printf("ok auxv.info.%s # %s %s\n", info[i].n, ON_FIREBOX ? "firebox" : "ref",
		       errno == ENOENT ? "absent" : "present");
	}
	fflush(stdout);
}

int main(int argc, char **argv)
{
	if (argc < 2) {
		fprintf(stderr, "usage: %s <scratch-dir>\n", argv[0]);
		return 100;
	}
	scratch = argv[1];
	snprintf(path_a, sizeof path_a, "%s/sc_a", scratch);
	snprintf(path_b, sizeof path_b, "%s/sc_b", scratch);
	snprintf(path_dir, sizeof path_dir, "%s/sc_dir", scratch);
	snprintf(path_lnk, sizeof path_lnk, "%s/sc_lnk", scratch);
	unlink(path_a);
	unlink(path_b);
	unlink(path_lnk);
	rmdir(path_dir);
	if (write_file(path_a, "hello world 0123456789\n\n") || mkdir(path_dir, 0755)
	    || symlink(path_a, path_lnk)) {
		fprintf(stderr, "sc: cannot set up %s: %s\n", scratch, strerror(errno));
		return 100;
	}

	progress("(setup)");
	pthread_t wd;
	if (pthread_create(&wd, 0, watchdog, 0)) {
		fprintf(stderr, "sc: no watchdog thread\n");
		return 100;
	}
	pthread_detach(wd);

	futex_timeout_rows();
	futex_errno_rows();
	futex_wake_rows();
	futex_load_rows();
	gettid_rows();
	getrandom_rows();
	statx_rows();
	copy_rows();
	unimpl_rows();
	dispatch_rows();
	sys_rows();
	auxv_rows();

	printf("# %d failed\n", failures);
	return failures;
}
