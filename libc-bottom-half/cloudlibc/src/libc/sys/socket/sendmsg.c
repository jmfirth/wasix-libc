#include <common/cancel.h>
#include <errno.h>
#include <common/net.h>

#include <sys/socket.h>
#include <__struct_msghdr.h>

#include <assert.h>
#include <wasi/api.h>
#include <errno.h>
#include <string.h>
#include <wasi/libc.h>

ssize_t sendmsg(int socket, const struct msghdr* msg, int flags) {
  if (msg->msg_iov == NULL) {
	errno = EINVAL;
	return -1;
  }
#ifdef __linux__
  // firebox#B16 L7 — no import carries ancillary data, so a control message
  // can neither be sent nor be dropped: dropping it is a false success (an
  // SCM_RIGHTS sender would see its byte count while the peer gets no
  // descriptor). The headers are walked as Linux's __scm_send walks them, so
  // a malformed one is EINVAL as there; any well-formed one is EOPNOTSUPP, the
  // POSIX answer for an unsupported option, and nothing is sent. A buffer too
  // short for a header holds no message (CMSG_FIRSTHDR is NULL) and sends as
  // if absent. SCM_RIGHTS becomes real only with an additive import.
  if (msg->msg_controllen > 0x7fffffff) {
    errno = ENOBUFS;
    return -1;
  }
  if (msg->msg_controllen >= sizeof(struct cmsghdr)) {
    const unsigned char *ctl = msg->msg_control;
    size_t size = msg->msg_controllen, at = 0;
    while (at + sizeof(struct cmsghdr) <= size) {
      const struct cmsghdr *c = (const struct cmsghdr *)(ctl + at);
      if (c->cmsg_len < sizeof(struct cmsghdr) || c->cmsg_len > size - at) {
        errno = EINVAL;
        return -1;
      }
      at += CMSG_ALIGN(c->cmsg_len);
    }
    errno = EOPNOTSUPP;
    return -1;
  }
#endif

  __wasi_ciovec_t *si_data = (__wasi_ciovec_t *)msg->msg_iov;
  size_t si_data_len = msg->msg_iovlen;

  __wasi_size_t so_datalen;
  __wasi_siflags_t si_flags = 0;
  __wasi_errno_t error;

  if ((flags & MSG_DONTWAIT) != 0) { si_flags |= __WASI_SIFLAGS_SEND_DONT_WAIT; }
  if ((flags & MSG_NOSIGNAL) != 0) { si_flags |= __WASI_SIFLAGS_SEND_NO_SIGNAL; }
#ifdef __linux__  // firebox#HA1 is linux-family only: legacy frozen (#B16 RET, firebox#9VQ)
  if ((flags & MSG_OOB) != 0) { si_flags |= __WASI_SIFLAGS_SEND_OOB; }  // firebox#HA1
#endif

  if (msg->msg_name == NULL) {
    // firebox#TWX — POSIX XSH 2.9.5 cancellation point. Observe an
    // already-pending cancel BEFORE parking in the host await.
    __cloudlibc_testcancel();

    error = __CLOUDLIBC_CP_CALL(socket, __CLOUDLIBC_CP_SEND,
      __wasi_sock_send(socket, si_data, si_data_len, si_flags, &so_datalen));
  } else {
    struct sockaddr *addr = (struct sockaddr *)msg->msg_name;
    socklen_t addrlen = msg->msg_namelen;
    __wasi_addr_port_t peer_addr;
    // firebox#EK0 — a guest `E*`, in its own variable of its own type, so it
    // cannot reach the `__wasilibc_errno_from_wasi` at the bottom of this
    // function. `error` holds the host's code and only the host's code.
    // See the note in common/net.h.
    int guest_error = sockaddr_to_wasi(addr, addrlen, &peer_addr);
    if (guest_error != 0) {
      errno = guest_error;
      return -1;
    }
    error = __CLOUDLIBC_CP_CALL(socket, __CLOUDLIBC_CP_SEND,
      __wasi_sock_send_to(socket, si_data, si_data_len, si_flags, &peer_addr, &so_datalen));
  }

  if (error != 0) {
    // firebox#TWX — a cancel that arrived while we were parked. Keyed on
    // EINTR (musl's `__syscall_cp_c` rule, pthread_cancel.c:92) so a COMPLETED
    // call never discards what it already consumed. Never returns if a cancel
    // is pending and enabled.
    __cloudlibc_testcancel_if_intr(error);
    errno = __wasilibc_errno_from_wasi(error);
    return -1;
  }
  return so_datalen;
}
