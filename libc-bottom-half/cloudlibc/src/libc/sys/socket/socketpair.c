#include <sys/socket.h>
#include <__header_netinet_in.h>

#include <assert.h>
#include <wasi/api.h>
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <unistd.h>
#include <wasi/libc.h>
#include <common/fbx_wire.h>

int socketpair(int domain, int ty, int protocol, int *restrict socket_vector) {
  int fd1, fd2;

  // Linux accepts SOCK_CLOEXEC/SOCK_NONBLOCK OR'd into the type (since
  // 2.6.27), but the runtime's sock_pair parses the raw type value and
  // returns ENOTSUP for anything that isn't a bare SOCK_* type. Mask the
  // flags out and apply each via fcntl after creation, like pipe2 does
  // (firebox#ENM finding C4; same fix as socket.c). The flags also defeated
  // the protocol-defaulting switch below.
  int flags = ty & (SOCK_CLOEXEC | SOCK_NONBLOCK);
  ty &= ~(SOCK_CLOEXEC | SOCK_NONBLOCK);
#ifdef __linux__
  // firebox#B67 (SYS): the inet families have no socketpair operation on
  // Linux (sock_no_socketpair: EOPNOTSUPP); only AF_UNIX makes a pair. The
  // host made a connected pair anyway, a success Linux never gives.
  if (domain == AF_INET || domain == AF_INET6) {
    errno = EOPNOTSUPP;
    return -1;
  }
#endif

  if(!protocol) {
    switch (ty)
    {
    case SOCK_STREAM:
      protocol = IPPROTO_TCP;
      break;
    case SOCK_DGRAM:
      protocol = IPPROTO_UDP;
      break;
    }
  }
#ifdef __linux__
  // firebox#B16 L4b: family and type are libc values; the import takes
  // wire values (census rows address_family/sock_type TO). The legacy
  // AF_*/SOCK_* are the wire numbers and pass straight through.
  __wasi_address_family_t wire_af;
  __wasi_sock_type_t wire_type;
  int guest_error = __fbx_wire_af_to(domain, &wire_af);
  if (guest_error == 0)
    guest_error = __fbx_wire_socktype_to(ty, &wire_type);
  if (guest_error != 0) {
    errno = guest_error;
    return -1;
  }
  __wasi_errno_t error = __wasi_sock_pair(wire_af, wire_type, protocol, &fd1, &fd2);
#else
  __wasi_errno_t error = __wasi_sock_pair(domain, ty, protocol, &fd1, &fd2);
#endif
  if (error != 0) {
    errno = __wasilibc_errno_from_wasi(error);
    return -1;
  }

  if (flags & SOCK_CLOEXEC) {
    if (fcntl(fd1, F_SETFD, FD_CLOEXEC) < 0 || fcntl(fd2, F_SETFD, FD_CLOEXEC) < 0) {
      int saved_errno = errno;
      close(fd1);
      close(fd2);
      errno = saved_errno;
      return -1;
    }
  }
  if (flags & SOCK_NONBLOCK) {
    int fl1 = fcntl(fd1, F_GETFL);
    int fl2 = fcntl(fd2, F_GETFL);
    if (fl1 < 0 || fl2 < 0 ||
        fcntl(fd1, F_SETFL, fl1 | O_NONBLOCK) < 0 ||
        fcntl(fd2, F_SETFL, fl2 | O_NONBLOCK) < 0) {
      int saved_errno = errno;
      close(fd1);
      close(fd2);
      errno = saved_errno;
      return -1;
    }
  }

  socket_vector[0] = fd1;
  socket_vector[1] = fd2;
  return 0;
}
