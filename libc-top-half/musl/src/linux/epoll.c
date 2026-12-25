#include <wasi/api.h>
#include <sys/epoll.h>
#include <signal.h>
#include <pthread.h>   /* firebox#B28 — pthread_sigmask, for epoll_pwait */
#include <errno.h>
#include <fcntl.h>     /* firebox#RK5 — fcntl/F_SETFD/FD_CLOEXEC for EPOLL_CLOEXEC */
#include <unistd.h>    /* firebox#RK5 — close, on the mark-failure path */
#include <wasi/libc.h>
#ifdef __linux__
#include "pthread_impl.h"   /* firebox#MW3 — sigdispatch_tick, for epoll_pwait */
#endif

int epoll_create(int size)
{
    if (size<=0)
    {
        errno = EINVAL;
        return -1;
    }
    int ret_val = 0;
    int error = __wasi_epoll_create(&ret_val);
    if (error == 0)
    {
        return ret_val;
    }
    errno = __wasilibc_errno_from_wasi(error);
    return -1;
}

/* firebox#RK5 — epoll_create1 DISCARDED ITS FLAGS ARGUMENT.
 *
 * `EPOLL_CLOEXEC` is the only flag Linux defines here, and it was thrown away:
 * a guest asking for a close-on-exec epoll descriptor got one that survived
 * exec, at exit 0 with a valid fd. Nothing at the call site can see it. The
 * leak surfaces far from the cause, in a child that inherited a descriptor it
 * should never have seen — a fail-open where the broken state is
 * indistinguishable from the working one, which invariant 3 admits no
 * deferral for.
 *
 * `__wasi_epoll_create` takes no argument at all, so there is no flag to pass
 * through. The fd is marked after creation with `fcntl(F_SETFD, FD_CLOEXEC)`,
 * which is the mechanism the rest of this libc already uses for exactly this
 * shape — a create syscall with no fdflagsext parameter: socket.c (SOCK_CLOEXEC),
 * accept.c (accept4's SOCK_CLOEXEC), socketpair.c and cloudlibc's pipe2.c all
 * do the same, and fcntl.c's F_SETFD arm is what turns it into
 * `__WASI_FDFLAGSEXT_CLOEXEC` on the fd table. Not a new path.
 *
 * The close-on-failure is not defensive padding: returning a usable fd whose
 * requested cloexec was silently not applied would reintroduce the exact
 * fail-open this fixes, so a descriptor that cannot be marked is not handed
 * back. Same shape as socket.c's, errno preserved across the close.
 *
 * Unknown bits are EINVAL because that is what Linux does (`if (flags &
 * ~EPOLL_CLOEXEC) return -EINVAL;` in do_epoll_create), and because accepting
 * them silently is how the dropped flag went unnoticed in the first place.
 */
int epoll_create1(int flags)
{
    if (flags & ~EPOLL_CLOEXEC)
    {
        errno = EINVAL;
        return -1;
    }

    int fd = epoll_create(1);
    if (fd < 0)
    {
        return -1;
    }

    if (flags & EPOLL_CLOEXEC)
    {
        if (fcntl(fd, F_SETFD, FD_CLOEXEC) < 0)
        {
            int saved_errno = errno;
            close(fd);
            errno = saved_errno;
            return -1;
        }
    }

    return fd;
}

/* firebox#XBX — epoll_ctl RETURNED A RAW WASI ERRNO, NOT -1 WITH errno SET.
 *
 * `__wasi_epoll_ctl` returns a `__wasi_errno_t`, and both `return` statements
 * below handed it straight back to the guest. Linux's epoll_ctl returns 0 or
 * -1 with errno set, so `if (epoll_ctl(...) < 0)` -- the way every caller
 * writes it -- saw SUCCESS on every failure, and the failure left errno
 * untouched, so even a caller that checked `!= 0` had nothing to report. A
 * fail-open where broken state is indistinguishable from working state;
 * invariant 3 admits no deferral for that.
 *
 * The translation is not decorative even though it is the identity today. The
 * naive `errno = err; return -1;` would be accidentally right until #87F step
 * 4 renumbers the guest side, and would then silently hand back a plausible
 * wrong errno with nothing to flag it -- a bad fd reporting the guest meaning
 * of WASI 8 rather than EBADF. Written with the translation, it is correct in
 * both numbering worlds.
 *
 * Checked against the whole file, since the class is the unit: epoll_create
 * (:8) and epoll_pwait (:57) already translate and return -1, and
 * epoll_create1/epoll_wait delegate to them, so epoll_ctl was the only carrier.
 */
static inline int __fbx_epoll_ctl_finish(__wasi_errno_t error)
{
    if (error != 0)
    {
        errno = __wasilibc_errno_from_wasi(error);
        return -1;
    }
    return 0;
}

/* firebox#5XC — EPOLLEXCLUSIVE was dropped on the way to the host, so a
 * caller asking for exclusive wakeups got a plain registration and none of
 * the EINVALs Linux gives its misuse (EPOLL_CTL_MOD, an epoll target, events
 * outside IN|OUT|ERR|HUP|ET|EXCLUSIVE). The wasix bit is 1<<8, declared by
 * the host in wasi-types' wasix_manual.rs; the generated header lacks it. */
#ifndef __WASI_EPOLL_TYPE_EPOLLEXCLUSIVE
#define __WASI_EPOLL_TYPE_EPOLLEXCLUSIVE ((__wasi_epoll_type_t)+(1 << 8))
#endif

int epoll_ctl(int fd, int op, int fd2, struct epoll_event *ev)
{
    if (ev)
    {
        struct __wasi_epoll_event_t ev2;

        ev2.events = 0;
        if ((ev->events & EPOLLIN) != 0)
            ev2.events |= __WASI_EPOLL_TYPE_EPOLLIN;
        if ((ev->events & EPOLLOUT) != 0)
            ev2.events |= __WASI_EPOLL_TYPE_EPOLLOUT;
        if ((ev->events & EPOLLRDHUP) != 0)
            ev2.events |= __WASI_EPOLL_TYPE_EPOLLRDHUP;
        if ((ev->events & EPOLLPRI) != 0)
            ev2.events |= __WASI_EPOLL_TYPE_EPOLLPRI;
        if ((ev->events & EPOLLERR) != 0)
            ev2.events |= __WASI_EPOLL_TYPE_EPOLLERR;
        if ((ev->events & EPOLLHUP) != 0)
            ev2.events |= __WASI_EPOLL_TYPE_EPOLLHUP;
        if ((ev->events & EPOLLET) != 0)
            ev2.events |= __WASI_EPOLL_TYPE_EPOLLET;
        if ((ev->events & EPOLLONESHOT) != 0)
            ev2.events |= __WASI_EPOLL_TYPE_EPOLLONESHOT;
        if ((ev->events & EPOLLEXCLUSIVE) != 0)
            ev2.events |= __WASI_EPOLL_TYPE_EPOLLEXCLUSIVE;
        ev2.data.ptr = (__wasi_pointersize_t)ev->data.ptr;
        ev2.data.fd = fd2;
        ev2.data.data1 = ev->data.u32;
        ev2.data.data2 = ev->data.u64;
        return __fbx_epoll_ctl_finish(__wasi_epoll_ctl(fd, op, fd2, &ev2));
    }
    return __fbx_epoll_ctl_finish(__wasi_epoll_ctl(fd, op, fd2, NULL));
}

int epoll_pwait(int fd, struct epoll_event *ev, int cnt, int to, const sigset_t *sigs)
{
    /* firebox#B28 — APPLY THE CALLER'S SIGMASK AROUND THE WAIT.
     *
     * Second carrier of pselect's fail-open. `(void)sigs;` accepted the
     * argument and discarded it, so `epoll_pwait`'s entire reason to exist over
     * `epoll_wait` — atomically unblocking a signal for the duration of the
     * wait, so the canonical "block SIGCHLD, test a flag, then wait" pattern
     * has no race window — silently did nothing. There is no error and no
     * symptom at the call site: the broken state is indistinguishable from the
     * working one, which is why an explicit `(void)` cast survived here.
     * Invariant 3 admits no deferral for a fail-open; invariant 1 says fix the
     * class, and this is the same class as pselect.c.
     *
     * Same save/set/wait/restore shape as pselect.c — see that file for the
     * measurement and the pthread_sigmask drain semantics that make a signal
     * pending outside the wait get dispatched as soon as the mask is
     * installed. */
    sigset_t saved_mask;
    int mask_applied = 0;
#ifdef __linux__
    /* Linux family only: legacy frozen (#B16 RET, firebox#9VQ). */
    struct pthread *self = __pthread_self();
    int tick = self->sigdispatch_tick;
    /* A pending signal that the mask unblocks ends Linux's epoll_pwait even if
     * it is ignored: do_epoll_wait returns EINTR for it, where pselect and
     * ppoll wait on. It is gone from the pending set after that. */
    int ends_wait = 0;
    if (sigs != NULL) {
        sigset_t pending;
        sigpending(&pending);
        for (size_t i = 0; i < _NSIG / 8 / sizeof *pending.__bits; i++)
            if (pending.__bits[i] & ~sigs->__bits[i])
                ends_wait = 1;
    }
#endif
    if (sigs != NULL) {
        if (pthread_sigmask(SIG_SETMASK, sigs, &saved_mask) == 0) {
            mask_applied = 1;
        }
    }
    __wasi_size_t ret_val;
    struct __wasi_epoll_event_t ev2[64];
    __wasi_timestamp_t timeout;
    if (to < 0) {
        timeout = 0xffffffffffffffff;
    } else {
        timeout = (__wasi_timestamp_t)to * 1000000;
    }
    if (cnt > 64)
    {
        cnt = 64;
    }
#ifdef __linux__
    /* firebox#MW3 — the mask above ran the handler of a signal that was
     * already pending: no wait, which nothing would end, but what is ready,
     * and EINTR if nothing is, as on Linux. Asked immediately before the
     * import, for the reason given at __cloudlibc_handler_ran_since (cloudlibc
     * common/cancel.h). With a zero timeout Linux returns 0 without looking at
     * signals. */
    int cut_short = 0;
    if (mask_applied && to != 0 && (ends_wait || self->sigdispatch_tick != tick)) {
        cut_short = 1;
        timeout = 0;
    }
#endif
    int error = __wasi_epoll_wait(fd, &ev2[0], cnt, timeout, &ret_val);
#ifdef __linux__
    if (error == 0 && ret_val == 0 && cut_short)
        error = __WASI_ERRNO_INTR;
#endif
    /* firebox#B28 — restore before touching errno below: pthread_sigmask's
     * SIG_SETMASK drain can dispatch a handler, and a handler may clobber
     * errno. Placed here so EVERY return path below is covered by one
     * restore. */
    if (mask_applied) {
        pthread_sigmask(SIG_SETMASK, &saved_mask, NULL);
    }
    if (error == 0)
    {
        cnt = ret_val;
        for (int c = 0; c < cnt; c++)
        {
            ev[c].events = 0;
            if ((ev2[c].events & __WASI_EPOLL_TYPE_EPOLLIN) != 0)
                ev[c].events |= EPOLLIN;
            if ((ev2[c].events & __WASI_EPOLL_TYPE_EPOLLOUT) != 0)
                ev[c].events |= EPOLLOUT;
            if ((ev2[c].events & __WASI_EPOLL_TYPE_EPOLLRDHUP) != 0)
                ev[c].events |= EPOLLRDHUP;
            if ((ev2[c].events & __WASI_EPOLL_TYPE_EPOLLPRI) != 0)
                ev[c].events |= EPOLLPRI;
            if ((ev2[c].events & __WASI_EPOLL_TYPE_EPOLLERR) != 0)
                ev[c].events |= EPOLLERR;
            if ((ev2[c].events & __WASI_EPOLL_TYPE_EPOLLHUP) != 0)
                ev[c].events |= EPOLLHUP;
            if ((ev2[c].events & __WASI_EPOLL_TYPE_EPOLLET) != 0)
                ev[c].events |= EPOLLET;
            if ((ev2[c].events & __WASI_EPOLL_TYPE_EPOLLONESHOT) != 0)
                ev[c].events |= EPOLLONESHOT;
#ifdef __linux__
            /* firebox#3GK — epoll_data COMES BACK AS THE CALLER STORED IT.
             *
             * Linux treats epoll_data as an opaque 64-bit value: epoll_wait
             * returns exactly what epoll_ctl was given, whichever union member
             * the caller wrote. The legacy arm below guesses the member
             * (ptr if non-zero, else fd, else u32, else u64), and every guess
             * alters the value: data.u64 = 0 comes back as the registered fd,
             * and at wasm32 a non-zero ptr writes only the low 32 bits, leaving
             * the caller's stale high half. tokio's IO driver stores Token(0)
             * for its waker and a pointer for every other token, so it read a
             * wake as a pointer to address 6 and aborted (mio's own tests
             * fail the same way). A fail-open: the altered value is
             * indistinguishable from a real one.
             *
             * epoll_ctl stores all 64 bits in data2 and the host returns them
             * unchanged at both widths, so the whole union is data2. The
             * legacy family keeps its decoding (frozen). */
            ev[c].data.u64 = ev2[c].data.data2;
#else
            if (ev2[c].data.ptr)
            {
                ev[c].data.ptr = (void *)ev2[c].data.ptr;
            }
            else if (ev2[c].data.fd)
            {
                ev[c].data.fd = ev2[c].data.fd;
            }
            else if (ev2[c].data.data1)
            {
                ev[c].data.u32 = ev2[c].data.data1;
            }
            else
            {
                ev[c].data.u64 = ev2[c].data.data2;
            }
#endif
        }
        return (int)ret_val;
    }
    errno = __wasilibc_errno_from_wasi(error);
    return -1;
}

int epoll_wait(int fd, struct epoll_event *ev, int cnt, int to)
{
    return epoll_pwait(fd, ev, cnt, to, 0);
}
