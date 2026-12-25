// Copyright (c) 2015-2016 Nuxi, https://nuxi.nl/
//
// SPDX-License-Identifier: BSD-2-Clause

#include <common/cancel.h>
#include <common/time.h>
#include <pthread.h>

#include <sys/select.h>

#include <signal.h>
#include <wasi/api.h>
#include <errno.h>
#include <stdbool.h>
#include <wasi/libc.h>

// firebox#2W2 — conditions-only event; see poll.c.
#ifndef __WASI_EVENTRWFLAGS_FD_READWRITE_NOT_READY
#define __WASI_EVENTRWFLAGS_FD_READWRITE_NOT_READY ((__wasi_eventrwflags_t)(1 << 3))
#endif

// firebox#D7S — fd_set is the POSIX bitmask (<sys/select.h>), and this
// definition is emitted as `__pselect_fdmask`: the header redirects the name.
// The unversioned `pselect`/`select` symbols are the legacy {count,list} ABI,
// defined in select_legacy.c on top of this function.
//
// Like Linux (fs/select.c), only the first `nfds` bits of each set are read,
// word by word, and on success every word covering those bits is rewritten to
// hold exactly the ready descriptors; bits past `nfds` in the last word are
// cleared. `nfds` is not capped at FD_SETSIZE: a caller may pass a larger
// bitmap of its own, as it may on Linux.
#define FDMASK_BITS ((int)(8 * sizeof(unsigned long)))

static size_t fdmask_words(int nfds) {
  return ((size_t)nfds + FDMASK_BITS - 1) / FDMASK_BITS;
}

static unsigned long fdmask_word(const fd_set *set, size_t word, int nfds) {
  unsigned long bits = set->fds_bits[word];
  size_t tail = (size_t)nfds - word * FDMASK_BITS;
  if (tail < (size_t)FDMASK_BITS)
    bits &= (1UL << tail) - 1;
  return bits;
}

static size_t fdmask_count(const fd_set *set, int nfds) {
  size_t n = 0;
  if (set != NULL) {
    for (size_t w = 0, e = fdmask_words(nfds); w < e; ++w)
      n += (size_t)__builtin_popcountl(fdmask_word(set, w, nfds));
  }
  return n;
}

static size_t fdmask_subscribe(const fd_set *set, int nfds,
                               __wasi_eventtype_t type,
                               __wasi_subscription_t *subscriptions) {
  size_t n = 0;
  if (set == NULL)
    return 0;
  for (size_t w = 0, e = fdmask_words(nfds); w < e; ++w) {
    for (unsigned long bits = fdmask_word(set, w, nfds); bits != 0;
         bits &= bits - 1) {
      int fd = (int)(w * FDMASK_BITS) + __builtin_ctzl(bits);
      __wasi_subscription_t *subscription = &subscriptions[n++];
      *subscription = (__wasi_subscription_t){
          .userdata = (uintptr_t)(intptr_t)fd,
          .u.tag = type,
      };
      if (type == __WASI_EVENTTYPE_FD_READ)
        subscription->u.u.fd_read.file_descriptor = fd;
      else
        subscription->u.u.fd_write.file_descriptor = fd;
    }
  }
  return n;
}

static void fdmask_clear(fd_set *set, int nfds) {
  if (set != NULL) {
    for (size_t w = 0, e = fdmask_words(nfds); w < e; ++w)
      set->fds_bits[w] = 0;
  }
}

#ifdef __linux__
// Linux family only: legacy frozen (#B16 RET, firebox#9VQ).
// firebox#2W2 — a conditions-only event (see poll.c) marks the set
// Linux's select marks for that condition: POLLIN_SET holds POLLHUP and
// POLLERR, POLLOUT_SET holds POLLERR. A hangup is not writability.
static bool marks_set(const __wasi_event_t *event) {
  if (event->type != __WASI_EVENTTYPE_FD_READ &&
      event->type != __WASI_EVENTTYPE_FD_WRITE)
    return false;
  __wasi_eventrwflags_t f = event->fd_readwrite.flags;
  if (f & __WASI_EVENTRWFLAGS_FD_READWRITE_NOT_READY)
    return (f & __WASI_EVENTRWFLAGS_FD_READWRITE_ERROR) ||
           (event->type == __WASI_EVENTTYPE_FD_READ &&
            (f & __WASI_EVENTRWFLAGS_FD_READWRITE_HANGUP));
  return true;
}
#endif

int pselect(int nfds, fd_set *restrict readfds, fd_set *restrict writefds,
            fd_set *restrict errorfds, const struct timespec *restrict timeout,
            const sigset_t *sigmask) {
  // Negative file descriptor upperbound.
  if (nfds < 0) {
    errno = EINVAL;
    return -1;
  }

  // Determine the maximum number of events: one per set bit, plus the timeout.
  size_t maxevents = fdmask_count(readfds, nfds) + fdmask_count(writefds, nfds) + 1;
  __wasi_subscription_t subscriptions[maxevents];
  size_t nsubscriptions = 0;

  nsubscriptions += fdmask_subscribe(readfds, nfds, __WASI_EVENTTYPE_FD_READ,
                                     &subscriptions[nsubscriptions]);
  nsubscriptions += fdmask_subscribe(writefds, nfds, __WASI_EVENTTYPE_FD_WRITE,
                                     &subscriptions[nsubscriptions]);

  // Create extra event for the timeout.
  if (timeout != NULL) {
    __wasi_subscription_t *subscription = &subscriptions[nsubscriptions++];
    *subscription = (__wasi_subscription_t){
        .u.tag = __WASI_EVENTTYPE_CLOCK,
        .u.u.clock.id = __WASI_CLOCKID_REALTIME,
    };
    if (!timespec_to_timestamp_clamp(timeout, &subscription->u.u.clock.timeout)) {
      errno = EINVAL;
      return -1;
    }
  }

  // firebox#RDN — a descriptor-free infinite wait must not emit an
  // expired CLOCK. Use the largest representable relative deadline;
  // the signal-mask and EINTR paths below still end the wait faithfully.
  if (nsubscriptions == 0) {
    __wasi_subscription_t *subscription = &subscriptions[nsubscriptions++];
    *subscription = (__wasi_subscription_t){
        .u.tag = __WASI_EVENTTYPE_CLOCK,
        .u.u.clock.id = __WASI_CLOCKID_MONOTONIC,
        .u.u.clock.timeout = UINT64_MAX,
    };
  }

  // firebox#B28 — APPLY THE CALLER'S SIGMASK AROUND THE WAIT.
  //
  // POSIX: pselect atomically replaces the calling thread's blocked-signal mask
  // with *sigmask for the duration of the wait, then restores it. Without this
  // the parameter is accepted and silently discarded, which is FAIL-OPEN: the
  // call returns, the program proceeds, and the race window the canonical
  // pattern exists to close (block SIGCHLD, test a flag, then pselect with the
  // signal unblocked) is simply left open, with no error and no symptom at the
  // call site. Invariant 0: an honest ENOSYS is faithful, a false success never
  // is; invariant 3: a fail-open defect admits no deferral.
  //
  // Concretely: a signal the caller blocked outside pselect stays blocked
  // during the wait, so `__wasm_signal()` (sigaction.c) finds it blocked, calls
  // `__wasm_pend_signal()` and returns WITHOUT running the user handler. Any
  // caller gating progress on a handler-set flag (ninja's `s_sigchld_received`,
  // and every self-pipe-trick loop) then waits forever or busy-loops.
  //
  // `pthread_sigmask`'s SIG_SETMASK path drains signals the new mask unblocks
  // (pthread_sigmask.c), so a signal that arrived while blocked OUTSIDE pselect
  // is re-raised and dispatched as soon as the mask is installed — the POSIX
  // "no missed wakeup" property. Restoring the saved mask on the way out drains
  // symmetrically.
  //
  // This restores commit ddd3b05, which landed 2026-05-01 23:41:36 and was
  // deleted 8 seconds later by 782b63d — a rebase/replay accident, not a
  // decision. 782b63d's own socket-fd work is wanted and is left intact.
  sigset_t saved_mask;
  bool mask_applied = false;
#ifdef __linux__
  // Linux family only: legacy frozen (#B16 RET, firebox#9VQ).
  int tick = __cloudlibc_cp_tick();
#endif
  if (sigmask != NULL) {
    if (pthread_sigmask(SIG_SETMASK, sigmask, &saved_mask) == 0) {
      mask_applied = true;
    }
  }

#ifdef __linux__
  // firebox#MW3 — the clock's place in the list, filled in even without a
  // timeout, so that it takes one store to make the wait a zero-length one.
  size_t clock_slot = nsubscriptions;
  if (subscriptions[nsubscriptions - 1].u.tag == __WASI_EVENTTYPE_CLOCK)
    clock_slot--;
  else
    subscriptions[clock_slot] = (__wasi_subscription_t){
        .u.tag = __WASI_EVENTTYPE_CLOCK,
        .u.u.clock.id = __WASI_CLOCKID_REALTIME,
    };
  bool handler_ran = false;
#endif

  // Execute poll().
  __wasi_size_t nevents;
#ifdef __linux__
  __wasi_event_t events[nsubscriptions + 1];
#else
  __wasi_event_t events[nsubscriptions];
#endif
  // firebox#TWX — POSIX XSH 2.9.5 cancellation point. Observe an
  // already-pending cancel BEFORE parking in the host await.
  __cloudlibc_testcancel();

#ifdef __linux__
  // firebox#MW3 — the mask above ran the handler of a signal that was already
  // pending. GNU make's jobserver waits like this, with no timeout, for the
  // SIGCHLD of a child that has just ended, and slept for good.
  if (mask_applied && __cloudlibc_handler_ran_since(tick)) {
    subscriptions[clock_slot].u.u.clock.timeout = 0;
    nsubscriptions = clock_slot + 1;
    handler_ran = true;
  }
#endif
  __wasi_errno_t error =
      __wasi_poll_oneoff(subscriptions, events, nsubscriptions, &nevents);

  // Restore the caller's mask before touching errno: pthread_sigmask's drain
  // can dispatch a handler, and a handler is entitled to clobber errno.
  if (mask_applied) {
    pthread_sigmask(SIG_SETMASK, &saved_mask, NULL);
  }

  if (error != 0) {
    // firebox#TWX — a cancel that arrived while we were parked. Keyed on
    // EINTR (musl's `__syscall_cp_c` rule, pthread_cancel.c:92) so a COMPLETED
    // call never discards what it already consumed. Never returns if a cancel
    // is pending and enabled.
    __cloudlibc_testcancel_if_intr(error);
    // `nsubscriptions` is now never 0 (see the indefinite-wait block above), so
    // the host's empty-list `EINVAL` is unreachable from here and there is no
    // longer any case to relabel. Report what the runtime reported — in
    // particular `EINTR`, which is how an indefinite wait ends when a signal
    // handler runs.
    errno = __wasilibc_errno_from_wasi(error);
    return -1;
  }

  // Test for EBADF.
  for (size_t i = 0; i < nevents; ++i) {
    const __wasi_event_t *event = &events[i];
    if ((event->type == __WASI_EVENTTYPE_FD_READ ||
         event->type == __WASI_EVENTTYPE_FD_WRITE) &&
        event->error == __WASI_ERRNO_BADF) {
      errno = EBADF;
      return -1;
    }
  }

#ifdef __linux__
  if (handler_ran) {
    bool any = false;
    for (size_t i = 0; i < nevents; ++i)
      any |= marks_set(&events[i]);
    if (!any) {
      errno = EINTR;
      return -1;
    }
  }
#endif

  // Build result sets from poll_oneoff events. Only now, after every failure
  // return, are the caller's sets touched: POSIX leaves them unspecified on
  // error, and not clobbering them is the kinder reading.
  //
  // This implementation does not support polling for exceptional conditions,
  // such as out-of-band data on TCP sockets. errorfds comes back empty rather
  // than failing -- callers like curl pass errorfds to every select() call by
  // convention, and ENOSYS breaks the API.
  fdmask_clear(readfds, nfds);
  fdmask_clear(writefds, nfds);
  fdmask_clear(errorfds, nfds);
  int ready = 0;
  for (size_t i = 0; i < nevents; ++i) {
    const __wasi_event_t *event = &events[i];
#ifdef __linux__
    if (!marks_set(event))
      continue;
    fd_set *set = event->type == __WASI_EVENTTYPE_FD_READ ? readfds : writefds;
#else
    fd_set *set;
    if (event->type == __WASI_EVENTTYPE_FD_READ)
      set = readfds;
    else if (event->type == __WASI_EVENTTYPE_FD_WRITE)
      set = writefds;
    else
      continue;
#endif
    int fd = (int)(intptr_t)event->userdata;
    unsigned long bit = 1UL << (fd % FDMASK_BITS);
    unsigned long *word = &set->fds_bits[fd / FDMASK_BITS];
    if ((*word & bit) == 0) {
      *word |= bit;
      ++ready;
    }
  }
  return ready;
}
