// Copyright (c) 2015-2016 Nuxi, https://nuxi.nl/
//
// SPDX-License-Identifier: BSD-2-Clause

#include <assert.h>
#include <wasi/api.h>
#include <errno.h>
#include <fcntl.h>
#include <wasi/libc.h>
#include <common/fbx_wire.h>

// The legacy POSIX_FADV_* are the wire values. Linux swaps SEQUENTIAL and
// RANDOM (2, 1) against the wire (1, 2): census row advice TO.
#ifndef __linux__
static_assert(POSIX_FADV_DONTNEED == __WASI_ADVICE_DONTNEED,
              "Value mismatch");
static_assert(POSIX_FADV_NOREUSE == __WASI_ADVICE_NOREUSE, "Value mismatch");
static_assert(POSIX_FADV_NORMAL == __WASI_ADVICE_NORMAL, "Value mismatch");
static_assert(POSIX_FADV_RANDOM == __WASI_ADVICE_RANDOM, "Value mismatch");
static_assert(POSIX_FADV_SEQUENTIAL == __WASI_ADVICE_SEQUENTIAL,
              "Value mismatch");
static_assert(POSIX_FADV_WILLNEED == __WASI_ADVICE_WILLNEED,
              "Value mismatch");
#endif

int posix_fadvise(int fd, off_t offset, off_t len, int advice) {
  if (offset < 0 || len < 0)
    return EINVAL;
  /* firebox#87F: posix_fadvise REPORTS THROUGH ITS RETURN VALUE, not errno,
     so the host code has to be translated on the way out. The EINVAL two lines
     up is already a guest constant -- one function, both spaces, and only the
     host one converts. */
  __wasi_advice_t wire_advice;
  int guest_error = __fbx_wire_advice_to(advice, &wire_advice);
  if (guest_error != 0)
    return guest_error;
  return __wasilibc_errno_from_wasi(__wasi_fd_advise(fd, offset, len, wire_advice));
}
