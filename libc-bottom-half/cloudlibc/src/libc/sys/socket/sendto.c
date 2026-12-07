#include <errno.h>
#include <common/net.h>

#include <sys/socket.h>

#include <assert.h>
#include <wasi/api.h>
#include <errno.h>
#include <string.h>
#include <wasi/libc.h>

ssize_t sendto(int socket, const void *restrict buffer, size_t length, int flags, const struct sockaddr *restrict addr, socklen_t addrlen) {
  // A NULL address is send() (POSIX XSH sendto: a connection-mode socket
  // ignores the address, and Linux sends a connected datagram socket's data
  // to its peer); refusing it failed every sendto(fd, buf, n, 0, NULL, 0)
  // with EINVAL (firebox#B67 probe, MEASURED against Alpine: AF_UNIX stream
  // and datagram, connected UDP). send() reports an unconnected socket.
  if (addr == NULL) {
    return send(socket, buffer, length, flags);
  }
  if (buffer == NULL) {
	  errno = EINVAL;
	  return -1;
  }

  // Prepare input parameters.
  __wasi_ciovec_t iov = {.buf = buffer, .buf_len = length};
  __wasi_ciovec_t *si_data = &iov;
  size_t si_data_len = 1;
  __wasi_siflags_t si_flags = 0;

  if ((flags & MSG_DONTWAIT) != 0) { si_flags |= __WASI_SIFLAGS_SEND_DONT_WAIT; }
  if ((flags & MSG_NOSIGNAL) != 0) { si_flags |= __WASI_SIFLAGS_SEND_NO_SIGNAL; }
#ifdef __linux__  // firebox#HA1 is linux-family only: legacy frozen (#B16 RET, firebox#9VQ)
  if ((flags & MSG_OOB) != 0) { si_flags |= __WASI_SIFLAGS_SEND_OOB; }  // firebox#HA1
#endif

  __wasi_addr_port_t peer_addr;
  // firebox#EK0 — sockaddr_to_wasi diagnoses ENTIRELY IN THE GUEST and returns
  // a guest `E*`. No host call was made, so there is nothing for
  // __wasilibc_errno_from_wasi to translate; running it through the translator
  // would translate a guest constant a second time, which reads as correct
  // today only because the two numberings still coincide. Separate variable,
  // separate type. See the note in common/net.h.
  int guest_error = sockaddr_to_wasi(addr, addrlen, &peer_addr);
  if (guest_error != 0) {
    errno = guest_error;
    return -1;
  }

  // Perform system call.
  __wasi_size_t so_datalen;
  __wasi_errno_t error = __wasi_sock_send_to(socket, si_data, si_data_len, si_flags, &peer_addr, &so_datalen);
  if (error != 0) {
    errno = __wasilibc_errno_from_wasi(error);
    return -1;
  }
  return so_datalen;
}
