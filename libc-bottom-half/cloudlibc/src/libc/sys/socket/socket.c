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

int socket(int domain, int ty, int protocol) {
  int fd;

  // Linux accepts SOCK_CLOEXEC/SOCK_NONBLOCK OR'd into the type (since
  // 2.6.27), but the runtime's sock_open parses the raw type value and
  // returns ENOTSUP for anything that isn't a bare SOCK_* type — so before
  // this masking, socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0) hard-failed
  // and every ported daemon using the flags broke at socket() (firebox#ENM
  // finding C4). The flags also defeated the protocol-defaulting switch
  // below, which compares the full value. Mask them out and apply each via
  // fcntl after creation, like pipe2 does.
  int flags = ty & (SOCK_CLOEXEC | SOCK_NONBLOCK);
  ty &= ~(SOCK_CLOEXEC | SOCK_NONBLOCK);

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
  __wasi_errno_t error = __wasi_sock_open(wire_af, wire_type, protocol, &fd);
#else
  __wasi_errno_t error = __wasi_sock_open(domain, ty, protocol, &fd);
#endif
  if (error != 0) {
    errno = __wasilibc_errno_from_wasi(error);
    return -1;
  }

  if (flags & SOCK_CLOEXEC) {
    if (fcntl(fd, F_SETFD, FD_CLOEXEC) < 0) {
      int saved_errno = errno;
      close(fd);
      errno = saved_errno;
      return -1;
    }
  }
  if (flags & SOCK_NONBLOCK) {
    int fl = fcntl(fd, F_GETFL);
    if (fl < 0 || fcntl(fd, F_SETFL, fl | O_NONBLOCK) < 0) {
      int saved_errno = errno;
      close(fd);
      errno = saved_errno;
      return -1;
    }
  }

  return fd;
}
