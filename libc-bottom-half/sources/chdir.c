#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <wasi/api.h>
#include <wasi/libc-find-relpath.h>
#include <wasi/libc.h>
#include <common/fbx_path.h>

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

// fbx_path_dirfd with a copy of `path` in `*relative_buf`, for the programs that
// bring their own buffer (Rust's std). The name is from wasi-libc, where it
// split a path at a preopened directory. `*abs_prefix` is always empty now.
int __wasilibc_find_relpath_alloc(
    const char *path,
    const char **abs_prefix,
    char **relative_buf,
    size_t *relative_buf_len,
    int can_realloc
) {
    const int dirfd = fbx_path_dirfd(path);
    if (dirfd == -1)
        return -1;

    size_t len = strlen(path) + 1;
    if (*relative_buf_len < len) {
        if (!can_realloc) {
            errno = ERANGE;
            return -1;
        }
        // firebox#4SF: a strict allocator interposer (musl's flockfile-list test) rejects
        // realloc(NULL, n), so the first fill is a malloc.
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
    return dirfd;
}

int chdir(const char *path)
{
    if (fbx_check_path(path) != 0)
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
