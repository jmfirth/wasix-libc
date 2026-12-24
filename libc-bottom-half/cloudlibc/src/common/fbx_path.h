#ifndef COMMON_FBX_PATH_H
#define COMMON_FBX_PATH_H

// firebox#DSG, firebox#6ZB -- how a path call names its file to the host: the
// caller's pathname as it is, and beside it the directory it is looked up from.
// For the files that make path calls. Everything here is static: the shared
// libc is linked with --export-all, so a function that two files share would be
// one of its exported names for good.

#include <errno.h>
#include <stddef.h>
#include <wasi/api.h>
#include <common/fbx_wire.h>

// A program without the import getcwd2 (__wasixlibc_real.c) is one with a copy
// of the cwd's path, and the host refuses it the names below a former one. So
// every file that hands on a pathname has the import, also without getcwd.
__attribute__((used)) static __wasi_errno_t (*const fbx_imports_getcwd2)(
    uint8_t *, __wasi_pointersize_t *) = __wasi_getcwd;

static inline int fbx_check_path(const char *path)
{
#ifdef __linux__
    // firebox#R4G: NULL is EFAULT, the kernel's copy-in fault, not the byte at
    // wasm address 0 read as "" (see at_fdcwd.c).
    if (path == NULL) {
        errno = EFAULT;
        return -1;
    }
#endif
    // An empty pathname names nothing: ENOENT (POSIX 4.13), unless the caller's
    // own AT_EMPTY_PATH handling took it first (firebox#B67).
    if (path[0] == '\0') {
        errno = ENOENT;
        return -1;
    }
    return 0;
}

// The directory argument for `path`, to be handed to a path import together
// with `path` itself. It is not a descriptor. -1 with errno if `path` names
// nothing.
static inline int fbx_path_dirfd(const char *path)
{
    if (fbx_check_path(path) != 0)
        return -1;
    return path[0] == '/' ? FBX_WIRE_ROOT_FD : FBX_WIRE_CWD_FD;
}

#endif
