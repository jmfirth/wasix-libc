/*
 * firebox#S7K: ppoll(2), over poll() as pselect() is over its wait
 * (cloudlibc pselect.c, firebox#B28): the caller's mask is installed for
 * the duration and restored after. A handler that runs as the mask is
 * installed (a signal pending behind the old mask that the new one
 * unblocks) is the wakeup ppoll exists not to miss, so it ends the call with
 * EINTR before the wait, as it would on Linux, instead of being consumed
 * before a wait that then sleeps out its timeout (the dispatch counter is
 * sigsuspend's, firebox#XT7). A timeout longer than poll()'s int
 * milliseconds is waited out in parts. Linux's ppoll leaves *timeout
 * untouched (the kernel's raw call writes back; syscall() does that).
 */
#define _GNU_SOURCE
#include <poll.h>
#include <signal.h>
#include <errno.h>
#include <limits.h>
#include <time.h>
#include "pthread_impl.h"

static int wait_ms(const struct timespec *end)
{
	struct timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	long long ns = (long long)(end->tv_sec - now.tv_sec) * 1000000000LL + (end->tv_nsec - now.tv_nsec);
	if (ns <= 0) return 0;
	long long ms = (ns + 999999) / 1000000;
	return ms > INT_MAX ? INT_MAX : (int)ms;
}

int ppoll(struct pollfd *fds, nfds_t n, const struct timespec *to, const sigset_t *mask)
{
	struct timespec end;
	if (to) {
		if (to->tv_sec < 0 || to->tv_nsec < 0 || to->tv_nsec >= 1000000000L) {
			errno = EINVAL;
			return -1;
		}
		clock_gettime(CLOCK_MONOTONIC, &end);
		end.tv_sec += to->tv_sec;
		end.tv_nsec += to->tv_nsec;
		if (end.tv_nsec >= 1000000000L) {
			end.tv_sec++;
			end.tv_nsec -= 1000000000L;
		}
	}
	struct pthread *self = __pthread_self();
	int tick = self ? self->sigdispatch_tick : 0;
	sigset_t saved;
	if (mask && pthread_sigmask(SIG_SETMASK, mask, &saved)) {
		errno = EINVAL;
		return -1;
	}
	int r;
	if (mask && self && self->sigdispatch_tick != tick) {
		r = -1;
		errno = EINTR;
	} else {
		for (;;) {
			r = poll(fds, n, to ? wait_ms(&end) : -1);
			if (r != 0 || !to) break;
			struct timespec now;
			clock_gettime(CLOCK_MONOTONIC, &now);
			if (now.tv_sec > end.tv_sec || (now.tv_sec == end.tv_sec && now.tv_nsec >= end.tv_nsec)) break;
		}
	}
	if (mask) {
		int e = errno;
		pthread_sigmask(SIG_SETMASK, &saved, 0);
		errno = e;
	}
	return r;
}
