#include <signal.h>
#include <errno.h>
#include <string.h>
#include <time.h>
#ifdef __wasilibc_unmodified_upstream
#include "syscall.h"
#endif

#define IS32BIT(x) !((x)+0x80000000ULL>>32)
#define CLAMP(x) (int)(IS32BIT(x) ? (x) : 0x7fffffffU+((0ULL+(x))>>63))

#ifdef __wasilibc_unmodified_upstream
static int do_sigtimedwait(const sigset_t *restrict mask, siginfo_t *restrict si, const struct timespec *restrict ts)
{
#ifdef SYS_rt_sigtimedwait_time64
	time_t s = ts ? ts->tv_sec : 0;
	long ns = ts ? ts->tv_nsec : 0;
	int r = -ENOSYS;
	if (SYS_rt_sigtimedwait == SYS_rt_sigtimedwait_time64 || !IS32BIT(s))
		r = __syscall_cp(SYS_rt_sigtimedwait_time64, mask, si,
			ts ? ((long long[]){s, ns}) : 0, _NSIG/8);
	if (SYS_rt_sigtimedwait == SYS_rt_sigtimedwait_time64 || r!=-ENOSYS)
		return r;
	return __syscall_cp(SYS_rt_sigtimedwait, mask, si,
		ts ? ((long[]){CLAMP(s), ns}) : 0, _NSIG/8);;
#else
	return __syscall_cp(SYS_rt_sigtimedwait, mask, si, ts, _NSIG/8);
#endif
}
#endif

#ifdef __wasilibc_unmodified_upstream
int sigtimedwait(const sigset_t *restrict mask, siginfo_t *restrict si, const struct timespec *restrict timeout)
{
	int ret;
	do ret = do_sigtimedwait(mask, si, timeout);
	while (ret==-EINTR);
	return __syscall_ret(ret);
}
#else
#include <wasi/api.h>
#include "pthread_impl.h"
#include "fbx_vfork_pending.h"
#include "atomic.h"

/* firebox#43B / S5 — faithful synchronous signal acceptance (sigtimedwait,
 * and via it sigwait/sigwaitinfo).
 *
 * POSIX: sigtimedwait() suspends the calling thread until one of the signals
 * in `set` becomes pending, then atomically SELECTS it, CLEARS it from the
 * pending set, and RETURNS its number — WITHOUT running the signal's handler.
 * (The signals in `set` must be blocked by the caller for this to be the only
 * acceptance path; every Open POSIX S5 test blocks them first via
 * sigprocmask/sighold.) With `timeout` non-NULL, if no signal arrives within
 * the interval it returns -1/EAGAIN; a zero-valued timeout polls and returns
 * immediately. With `timeout` NULL it blocks indefinitely (sigwait/sigwaitinfo).
 *
 * WHY this lives in the substrate's libc and is built on the existing pending
 * machinery: a blocked signal is already PENDED instead of dispatched — a
 * thread-directed one in the thread's own set (self->pending_sigs[], by
 * __wasm_signal), a process-directed one once in the process's set
 * (__wasm_pending_sigs[], by the host; firebox#KFC). Synchronous acceptance is
 * therefore "atomically claim a pending bit in `set` and clear it" — no host
 * round-trip, no handler. The wait is on the existing per-thread sigsuspend
 * wake counter, which __wasm_pend_signal now bumps (see sigaction.c) so a
 * thread parked here is woken the instant a signal it is waiting for pends —
 * including a cross-thread pthread_kill targeting this thread (sigwait/6-2)
 * and a process-wide raise that exactly one of several waiters claims
 * (sigwait/6-1, the atomic test-and-clear gives single-consumer semantics). */

/* The process's pending set (a thread's own set is self->pending_sigs[]). */
extern volatile int __wasm_pending_sigs[];
void __wasm_drain_pending_sigs(void);

/* firebox#C2Q/#HPT — guest-side RT-signal siginfo FIFO (defined in
 * sigaction.c). The synchronous accept here is a CONSUMER of the same queue
 * the SA_SIGINFO async dispatch drains, so a sigqueue'd RT si_value is handed
 * back here too (sigwaitinfo/7-1: lowest-numbered RT signal first via the
 * low-to-high scan in __sigtw_claim, FIFO within a signal via the ring). */
__attribute__((__visibility__("hidden")))
int __fbx_signal_info_fill_si(int sig, siginfo_t *si);

/* Try to atomically claim a pending signal that is a member of `set`,
 * preferring the LOWEST-numbered signal (POSIX leaves selection unspecified
 * for non-RT signals but REQUIRES the lowest-numbered for queued RT signals —
 * sigwait/7-1). Checks the calling thread's own pending set first (where a
 * raise() or a pthread_kill-to-this-thread lands), then the process's
 * (where a process-directed signal lands, and any one waiter may claim it).
 * Returns the signo and sets *own to whether it came from this thread's set,
 * or returns 0 if nothing in `set` is pending.
 *
 * firebox#KFC — each set holds its OWN instance, so a claim clears exactly one
 * bit. This used to clear the process-wide bit as a "mirror" of an own claim
 * and the own bit as a "stale copy" of a process claim. With the host pending
 * a process-directed signal into the process's set ONCE (instead of a copy
 * into every blocking thread's own set), that destroyed the other instance:
 * Linux, a process-directed and a thread-directed SIGUSR1 to one blocked
 * thread that sigtimedwait()s twice, accepts both (#WW0 `directed-coalesce`).
 * And because the process's instance now exists only once, the atomic
 * fetch-and on that one word is the whole single-consumer arbitration: two
 * threads parked in sigwait cannot both accept one kill(getpid()) (#KFC;
 * MEASURED before: 2 accepts in 2 of 5 runs; Linux 1, always). */
static int __sigtw_claim(const sigset_t *set, int *own)
{
	struct pthread *self = __pthread_self();
	*own = 0;
	for (int sig = 1; sig < _NSIG; sig++) {
		if (!sigismember(set, sig)) continue;
		int word = (sig - 1) / 32;
		int bit  = 1 << ((sig - 1) % 32);
		if (self) {
			int prev = a_fetch_and(__fbx_thread_pending(self, word), ~bit);
			if (prev & bit) {
				*own = 1;
				return sig;
			}
		}
		int pprev = a_fetch_and(__fbx_process_pending(word), ~bit);
		if (pprev & bit) return sig;
	}
	return 0;
}

/* firebox#C2Q — RT depth coherence: re-mark `sig` pending in the set the
 * accepted instance came from while more queued records remain, so the next
 * accept finds them. firebox#KFC — the SAME set: re-marking both (what
 * __fbx_rtsig_repend used to do) turned one queue into two instances. */
static void __sigtw_repend(int sig, int own)
{
	struct pthread *self = __pthread_self();
	int word = (sig - 1) / 32;
	int bit  = 1 << ((sig - 1) % 32);
	if (own && self) a_or(__fbx_thread_pending(self, word), bit);
	else a_or(__fbx_process_pending(word), bit);
}

/* __timedwait(addr, val, clk, abs_timeout|NULL, priv) — declared in
 * pthread_impl.h (included above). Parks on *addr while it == val, until the
 * value changes (futex wake), EINTR, or the absolute deadline passes; returns
 * ETIMEDOUT on deadline, 0 otherwise. A NULL deadline blocks indefinitely. */

/* Register / clear THIS thread's sigwait acceptance set (the bits of `set`),
 * so __wasm_signal pends-rather-than-dispatches the awaited signals while we
 * wait. Cleared on EVERY exit path so a returned-from-sigwait thread resumes
 * normal handler delivery. */
static void __sigtw_set_acceptance(const sigset_t *set, int on)
{
	struct pthread *self = __pthread_self();
	if (!self) return;
	const int nwords = (_NSIG + 31) / 32;
	for (int w = 0; w < nwords; w++) {
		int bits = 0;
		if (on) {
			for (int b = 0; b < 32; b++) {
				int sig = w * 32 + b + 1;
				if (sig >= 1 && sig < _NSIG && sigismember(set, sig))
					bits |= (1 << b);
			}
		}
		a_store((volatile int *)&self->sigwait_set[w], bits);
	}
}

/* firebox#SGV — a POSIX timer's signal was accepted (sigaction.c's
 * __fbx_note_consumed has the whole contract). */
extern void __fbx_timer_signal_consumed(int sig, siginfo_t *si) __attribute__((__weak__));

/* Fill in the signal that was claimed from this thread's set (`*own`) or from the
 * process's. Returns 1 when more are left there and the caller must re-pend it,
 * 0 when not, and -1 when the mark stood for no signal at all.
 *
 * firebox#282 — a thread takes its own records and the process's, and counts what
 * is left of the same kind: another thread's are none of its business. `*own`
 * says afterwards whose the record was.
 *
 * firebox#9FX — a host that marks the signal itself does it in one step with
 * handing out the record. Doing it here once more could come after another thread
 * took the rest, and the mark would stand for nothing.
 *
 * firebox#A70 — the last case: every realtime signal has a record, and the
 * record is there before its mark. A waiter that finds more records re-pends
 * and takes them at once, so a mark can arrive when its record was already
 * taken: another process's sigqueue() while this one waits, or kill(getpid())
 * with pthread_kill() of the same signal. Such a mark is not a signal
 * (the handler path has the same rule, sigaction.c #PNB). It was returned as one,
 * with no value and SI_USER, in the place of one that stayed queued. Only the
 * process's mark: a thread's own is without a record when the queue was full, and
 * still stands for one signal.
 * A vfork child has one set for both, so nothing is skipped there: its 32
 * records are for all signals together, and a mark can be without one (#NGZ). */
static int __sigtw_fill_si(siginfo_t *si, int sig, int *own)
{
	/* firebox#SGV — the accepted instance's record is consumed whether or not
	 * the caller asked for it (sigtimedwait(set, NULL, ts) is valid). Leaving
	 * it queued handed it to a LATER instance. */
	siginfo_t local;
	if (!si) si = &local;
	/* firebox#C2Q/#HPT — if sigqueue enqueued a real siginfo record for this
	 * RT signal, hand back its si_value/si_code/si_pid/si_uid (POSIX: a
	 * synchronous accept returns the QUEUED value, FIFO within a signal; the
	 * caller's low-to-high scan in __sigtw_claim already picks the lowest RT
	 * signal first, so this just pops that signal's FIFO head). A standard
	 * signal's single record (SI_QUEUE, SI_ASYNCIO) pops the same way.
	 * firebox#2FX (CMQ) — then the host's record for it (another process's
	 * sigqueue, a queue notification, a host-coded SIGCHLD). */
	int left = 0, rt = sig >= SIGRTMIN, host_record = 0;
	if ((*own || !rt) && __fbx_sigq_take(sig, si, FBX_SIGQ_THREAD | !rt)) {
		left = __fbx_sigq_left(sig, FBX_SIGQ_THREAD);
	} else if ((host_record = __fbx_signal_info_fill_si(sig, si)) != 0) {
		/* The process's mark stands for the host's records and for those
		 * the process sent itself. The host is asked first: whether it has
		 * more only it can say, and here one look tells the rest. */
		left = host_record == 2;
		if (__fbx_sigq_left(sig, FBX_SIGQ_PROCESS)) left = 1, *own = 0;
	} else if (__fbx_sigq_take(sig, si, FBX_SIGQ_PROCESS)) {
		left = __fbx_sigq_left(sig, FBX_SIGQ_PROCESS);
		*own = 0;
	} else if (!*own && rt) {
		return -1;
	} else {
		/* Minimal siginfo: only si_signo is authoritative from the libc
		 * pending bitmask (a raise()/kill()-delivered signal carries no
		 * queued value). si_code SI_USER matches a kill()/raise()-delivered
		 * signal. */
		memset(si, 0, sizeof *si);
		si->si_signo = sig;
		si->si_code = SI_USER;
	}
	/* A timer's instance: SI_TIMER, si_value, si_timerid, si_overrun, and
	 * the timer settles (POSIX: the overrun count is reset on acceptance). */
	if (__fbx_timer_signal_consumed != NULL) __fbx_timer_signal_consumed(sig, si);
	return left;
}

/* Take one pending signal of `set`: its number, or 0 when none is pending.
 * This thread no longer accepts `set` when one was taken. */
static int __sigtw_take(const sigset_t *set, siginfo_t *si)
{
	int own, sig;
	while ((sig = __sigtw_claim(set, &own))) {
		__sigtw_set_acceptance(set, 0);
		int left = __sigtw_fill_si(si, sig, &own);
		if (left >= 0) {
			/* firebox#C2Q — RT depth coherence: __sigtw_claim cleared the
			 * pending bit, but if more queued records remain for this RT
			 * signal, re-mark it pending so the next accept finds them (FIFO
			 * depth). A no-op for a non-RT signal or a now-empty queue (the
			 * common single-instance case), so the standard-signal path is
			 * behaviorally unchanged. */
			if (left) __sigtw_repend(sig, own);
			/* What came while the queue was locked. */
			__wasm_drain_pending_sigs();
			return sig;
		}
		__sigtw_set_acceptance(set, 1);
	}
	return 0;
}

int sigtimedwait(const sigset_t *restrict set, siginfo_t *restrict si, const struct timespec *restrict timeout)
{
	if (!set) { errno = EINVAL; return -1; }
	if (timeout && (timeout->tv_nsec < 0 || timeout->tv_nsec >= 1000000000L
	                || timeout->tv_sec < 0)) {
		errno = EINVAL; return -1;
	}
	struct pthread *self = __pthread_self();
	if (!self) { errno = EINVAL; return -1; }

	/* Compute an absolute deadline for the bounded-wait case. A
	 * zero-valued timeout means "poll once, then EAGAIN". */
	struct timespec deadline;
	int have_deadline = 0;
	int zero_timeout = 0;
	if (timeout) {
		have_deadline = 1;
		if (timeout->tv_sec == 0 && timeout->tv_nsec == 0) zero_timeout = 1;
		struct timespec now;
		if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) {
			/* Fall back to a relative-from-zero deadline; still bounded. */
			now.tv_sec = 0; now.tv_nsec = 0;
		}
		deadline.tv_sec = now.tv_sec + timeout->tv_sec;
		deadline.tv_nsec = now.tv_nsec + timeout->tv_nsec;
		if (deadline.tv_nsec >= 1000000000L) {
			deadline.tv_sec++; deadline.tv_nsec -= 1000000000L;
		}
	}

	/* Make the awaited signals accepted-by-this-thread (pended, not
	 * dispatched) for the lifetime of the wait. Set BEFORE the first scan
	 * so a signal arriving between the scan and the park is pended, not
	 * lost to its handler. Cleared on every return below. */
	__sigtw_set_acceptance(set, 1);

	for (;;) {
		/* Sample the wake counter BEFORE scanning so a pend that races in
		 * between the scan and the park is not missed (the standard
		 * sample-then-recheck pattern, mirroring sigsuspend). */
		int tick = self->sigsuspend_tick;

		int sig = __sigtw_take(set, si);
		if (sig) return sig;

		if (zero_timeout) {
			/* Polled, nothing ready: POSIX EAGAIN. */
			__sigtw_set_acceptance(set, 0);
			errno = EAGAIN;
			return -1;
		}

		/* Park until the wake counter advances (a signal pended / a
		 * handler ran) or the deadline passes. __timedwait re-checks
		 * the value, so a wake that already moved `tick` returns at once. */
		int r = __timedwait(&self->sigsuspend_tick, tick, CLOCK_MONOTONIC,
		                    have_deadline ? &deadline : 0, 1);
		if (r == ETIMEDOUT) {
			/* One last claim attempt to close the race where the signal
			 * pended exactly as the wait timed out. */
			sig = __sigtw_take(set, si);
			if (sig) return sig;
			__sigtw_set_acceptance(set, 0);
			errno = EAGAIN;
			return -1;
		}
		/* EINTR / spurious wake / a different signal pended: loop and
		 * re-scan. (A signal NOT in `set` whose handler ran will have
		 * advanced the tick; we simply rescan and re-park.) The acceptance
		 * set stays registered across the loop. */
	}
}
#endif
