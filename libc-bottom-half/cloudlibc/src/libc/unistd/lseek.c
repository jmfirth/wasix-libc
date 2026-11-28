// Copyright (c) 2015-2016 Nuxi, https://nuxi.nl/
//
// SPDX-License-Identifier: BSD-2-Clause

#include <assert.h>
#include <wasi/api.h>
#include <errno.h>
#include <unistd.h>
#include <wasi/libc.h>

static_assert(SEEK_CUR == __WASI_WHENCE_CUR, "Value mismatch");
static_assert(SEEK_END == __WASI_WHENCE_END, "Value mismatch");
static_assert(SEEK_SET == __WASI_WHENCE_SET, "Value mismatch");

off_t __lseek(int fildes, off_t offset, int whence) {
#ifdef __linux__
  // firebox#B16 L4b (census row whence TO, XLATE): the wire has no
  // SEEK_DATA/SEEK_HOLE. Linux's generic_file_llseek treats the whole file
  // as data, which is the answer for any filesystem without hole tracking:
  // DATA at off < size is off, HOLE at off < size is size (the implicit
  // hole at EOF), and off >= size (or negative) is ENXIO. A descriptor that
  // cannot seek answers what a SEEK_CUR probe answers (ESPIPE on a pipe).
  if (whence == SEEK_DATA || whence == SEEK_HOLE) {
    __wasi_filesize_t here;
    __wasi_errno_t probe = __wasi_fd_seek(fildes, 0, __WASI_WHENCE_CUR, &here);
    if (probe != 0) {
      errno = probe == __WASI_ERRNO_NOTCAPABLE ? ESPIPE : __wasilibc_errno_from_wasi(probe);
      return -1;
    }
    __wasi_filestat_t st;
    __wasi_errno_t serr = __wasi_fd_filestat_get(fildes, &st);
    if (serr != 0) {
      errno = __wasilibc_errno_from_wasi(serr);
      return -1;
    }
    if (offset < 0 || (__wasi_filesize_t)offset >= st.size) {
      errno = ENXIO;
      return -1;
    }
    offset = whence == SEEK_DATA ? offset : (off_t)st.size;
    whence = SEEK_SET;
  }
#endif
  __wasi_filesize_t new_offset;
  __wasi_errno_t error =
      __wasi_fd_seek(fildes, offset, whence, &new_offset);
  if (error != 0) {
    errno = error == __WASI_ERRNO_NOTCAPABLE ? ESPIPE : __wasilibc_errno_from_wasi(error);
    return -1;
  }
  return new_offset;
}

extern __typeof(__lseek) lseek __attribute__((__weak__, alias("__lseek")));
