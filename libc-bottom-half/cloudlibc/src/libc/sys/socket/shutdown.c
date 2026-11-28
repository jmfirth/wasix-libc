// Copyright (c) 2015-2016 Nuxi, https://nuxi.nl/
//
// SPDX-License-Identifier: BSD-2-Clause

#include <sys/socket.h>

#include <assert.h>
#include <wasi/api.h>
#include <errno.h>
#include <wasi/libc.h>
#include <common/fbx_wire.h>

// The legacy SHUT_* are the wire bits, so the translation below is the
// identity there. Linux SHUT_RD/WR/RDWR are 0/1/2 (census row sdflags TO).
#ifndef __linux__
static_assert(SHUT_RD == __WASI_SDFLAGS_RD, "Value mismatch");
static_assert(SHUT_WR == __WASI_SDFLAGS_WR, "Value mismatch");
#endif

int shutdown(int socket, int how) {
  // Validate shutdown flags.
  if (how != SHUT_RD && how != SHUT_WR && how != SHUT_RDWR) {
    errno = EINVAL;
    return -1;
  }

  __wasi_sdflags_t wire_how;
  int guest_error = __fbx_wire_sdflags_to(how, &wire_how);
  if (guest_error != 0) {
    errno = guest_error;
    return -1;
  }
  __wasi_errno_t error = __wasi_sock_shutdown(socket, wire_how);
  if (error != 0) {
    errno = __wasilibc_errno_from_wasi(error);
    return -1;
  }
  return error;
}
