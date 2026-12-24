#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <wasi/api.h>
#include <wasi/libc-find-relpath.h>
#include <wasi/libc.h>
#include <common/fbx_wire.h>

// firebox#DSG: the current directory belongs to the host, which holds the
// directory itself and not its path. This libc keeps no copy: a relative name
// goes to the host as it is, relative to FBX_WIRE_CWD_FD, so it is looked up
// in the directory the process is in, also after that directory was moved,
// removed or replaced.
//
// Before this, a relative name was joined to a copy of the cwd's path here, and
// the absolute name was looked up from the root. If the directory was moved and
// another one put in its place, every relative name silently went to the other
// one.

static int check_path(const char *path)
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

// The directory argument for `path`, and a copy of `path` in `*relative_buf`.
// The name is from wasi-libc, where it split a path at a preopened directory;
// Rust's std and every caller in posix.c still ask it. `*abs_prefix` is always
// empty now. The result is not a descriptor: it can only be handed to a path
// import.
int __wasilibc_find_relpath_alloc(
    const char *path,
    const char **abs_prefix,
    char **relative_buf,
    size_t *relative_buf_len,
    int can_realloc
) {
    if (check_path(path) != 0)
        return -1;

    size_t len = strlen(path) + 1;
    if (*relative_buf_len < len) {
        if (!can_realloc) {
            errno = ERANGE;
            return -1;
        }
        // firebox #4SF: realloc(NULL,n) is spec-legal (== malloc(n), C99 7.20.3.4) but a strict
        // allocator interposer (musl's flockfile-list regression test) rejects the NULL case, and
        // this is the FIRST allocation on every path-based open (musl's raw sys_open never
        // allocates here). Use malloc for the initial fill so the allocation profile matches what
        // portable code, and Linux musl, expects.
        char *tmp = *relative_buf ? realloc(*relative_buf, len) : malloc(len);
        if (tmp == NULL) {
            errno = ENOMEM;
            return -1;
        }
        *relative_buf = tmp;
        *relative_buf_len = len;
    }
    memcpy(*relative_buf, path, len);
    *abs_prefix = "";
    return path[0] == '/' ? FBX_WIRE_ROOT_FD : FBX_WIRE_CWD_FD;
}

// A program without the import getcwd2 (__wasixlibc_real.c) is one with a copy
// of the cwd's path, and the host refuses it the names below a former one. So
// every program that has this function has the import, also without getcwd.
__attribute__((used)) static __wasi_errno_t (*const imports_getcwd2)(
    uint8_t *, __wasi_pointersize_t *) = __wasi_getcwd;

int chdir(const char *path)
{
    if (check_path(path) != 0)
        return -1;
    __wasi_errno_t error = __wasi_chdir(path);
    if (error != 0) {
        errno = __wasilibc_errno_from_wasi(error);
        return -1;
    }
    return 0;
}

// Exported by earlier builds, where it moved only the libc's copy of the cwd.
int chdir_legacy(const char *path)
{
    return chdir(path);
}

// Exported by earlier builds, where it read the host's cwd into that copy.
int __wasilibc_resync_cwd(void)
{
    return 0;
}

// Exported by earlier builds, where a vfork's parent marked that copy as stale.
__attribute__((__visibility__("hidden")))
void __wasilibc_cwd_vfork_end(void)
{
}
