// An object of its own, with its own copy of poll_since: a program that defines
// its own poll() and uses ppoll() must still link statically. A shared function
// would be one more exported name (--export-all exports hidden ones too).
// Linux family only: legacy frozen (#B16 RET, firebox#9VQ).
#ifdef __linux__
#define FBX_PPOLL
#include "poll.c"

// The whole milliseconds until `end`, rounded up: no wait is cut short.
static int wait_ms(const struct timespec *end) {
  struct timespec now;
  clock_gettime(CLOCK_MONOTONIC, &now);
  long long ns = (long long)(end->tv_sec - now.tv_sec) * 1000000000LL +
                 (end->tv_nsec - now.tv_nsec);
  if (ns <= 0)
    return 0;
  long long ms = (ns + 999999) / 1000000;
  return ms > INT_MAX ? INT_MAX : (int)ms;
}

// firebox#S7K — ppoll(2), over poll() as pselect() is over its wait
// (pselect.c, firebox#B28): the caller's mask is installed for the duration
// and restored after. A handler that runs as the mask is installed (a signal
// pending behind the old mask that the new one unblocks) is the wakeup ppoll
// exists not to miss, so it ends the call before the wait instead of being
// consumed before a wait that then sleeps out its timeout. poll_since makes
// that comparison, right before it waits (firebox#MW3); made here, it missed a
// signal whose handler ran in between. A timeout longer than poll()'s int
// milliseconds is waited out in parts. Linux's ppoll leaves *timeout untouched
// (the kernel's raw call writes back; syscall() does that).
int ppoll(struct pollfd *fds, nfds_t nfds, const struct timespec *timeout,
          const sigset_t *sigmask) {
  struct timespec end;
  if (timeout != NULL) {
    if (timeout->tv_sec < 0 || timeout->tv_nsec < 0 ||
        timeout->tv_nsec >= 1000000000L) {
      errno = EINVAL;
      return -1;
    }
    clock_gettime(CLOCK_MONOTONIC, &end);
    end.tv_sec += timeout->tv_sec;
    end.tv_nsec += timeout->tv_nsec;
    if (end.tv_nsec >= 1000000000L) {
      end.tv_sec++;
      end.tv_nsec -= 1000000000L;
    }
  }
  int tick = __cloudlibc_cp_tick();
  sigset_t saved;
  if (sigmask != NULL && pthread_sigmask(SIG_SETMASK, sigmask, &saved) != 0) {
    errno = EINVAL;
    return -1;
  }
  int r;
  for (;;) {
    r = poll_since(fds, nfds, timeout != NULL ? wait_ms(&end) : -1,
                   sigmask != NULL ? &tick : NULL);
    if (r != 0 || timeout == NULL)
      break;
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    if (now.tv_sec > end.tv_sec ||
        (now.tv_sec == end.tv_sec && now.tv_nsec >= end.tv_nsec))
      break;
  }
  if (sigmask != NULL) {
    int saved_errno = errno;
    pthread_sigmask(SIG_SETMASK, &saved, NULL);
    errno = saved_errno;
  }
  return r;
}
#endif
