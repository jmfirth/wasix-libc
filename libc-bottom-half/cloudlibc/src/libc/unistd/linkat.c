// Copyright (c) 2015-2016 Nuxi, https://nuxi.nl/
//
// SPDX-License-Identifier: BSD-2-Clause

#include <wasi/api.h>
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <unistd.h>
#include <wasi/libc.h>

int __wasilibc_nocwd_linkat(int fd1, const char *path1, int fd2, const char *path2, int flag) {
  // POSIX: reject unknown AT_* bits with EINVAL. linkat accepts
  // AT_SYMLINK_FOLLOW (no AT_EMPTY_PATH in the cloudlibc surface
  // here). See issue #24 patch J.
#ifdef __linux__
  // firebox#B16 L7 — AT_EMPTY_PATH with an empty path1 links the object fd1
  // names (an O_PATH descriptor, say): the host takes an empty old path as
  // exactly that. An empty path1 without the flag is ENOENT, as Linux.
  if ((flag & ~(AT_SYMLINK_FOLLOW | AT_EMPTY_PATH)) != 0) {
    errno = EINVAL;
    return -1;
  }
  if (path1[0] == '\0' && (flag & AT_EMPTY_PATH) == 0) {
    errno = ENOENT;
    return -1;
  }
#else
  if ((flag & ~AT_SYMLINK_FOLLOW) != 0) {
    errno = EINVAL;
    return -1;
  }
#endif
  // Create lookup properties.
  __wasi_lookupflags_t lookup1_flags = 0;
  if ((flag & AT_SYMLINK_FOLLOW) != 0)
    lookup1_flags |= __WASI_LOOKUPFLAGS_SYMLINK_FOLLOW;

  // Perform system call.
  __wasi_errno_t error = __wasi_path_link(fd1, lookup1_flags, path1, fd2, path2);
  if (error != 0) {
    errno = __wasilibc_errno_from_wasi(error);
    return -1;
  }
  return 0;
}
