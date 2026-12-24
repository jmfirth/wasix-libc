#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/statfs.h>
#include <sys/statvfs.h>
#include <wasi/api.h>
#include <wasi/api_firebox.h>
#include <wasi/libc.h>
#include <wasi/libc-find-relpath.h>

// firebox#7VA: statfs(2)/fstatfs(2) report the filesystem that serves the
// file, as the runtime measures it: the Linux magic number of the kind of
// filesystem it is (tmpfs for the in-memory root, procfs for /proc, the host's
// own for a host bind mount), and its capacity in blocks and inodes. The
// runtime answers over its one path_statfs import (an empty path names the
// descriptor itself, as AT_EMPTY_PATH does) with eleven 64-bit words in struct
// statfs order; this file only narrows them into the struct.
//
// statvfs/fstatvfs are derived from the same answer, the way musl derives them
// from the statfs syscall (src/stat/statvfs.c), so the two interfaces cannot
// disagree. Before #7VA statvfs filled a fixed 1 GiB, half-free volume on
// every path (firebox#RW2): a false success that df, installers and LTP read
// as measured. A runtime with no source (the browser) answers ENOSYS, and so
// does statvfs now: an old host's ENOSYS is the answer for all four.

static void fill_statfs(struct statfs *buf, const uint64_t w[11]) {
    memset(buf, 0, sizeof(*buf));
    buf->f_type = (unsigned long)w[0];
    buf->f_bsize = (unsigned long)w[1];
    buf->f_blocks = (fsblkcnt_t)w[2];
    buf->f_bfree = (fsblkcnt_t)w[3];
    buf->f_bavail = (fsblkcnt_t)w[4];
    buf->f_files = (fsfilcnt_t)w[5];
    buf->f_ffree = (fsfilcnt_t)w[6];
    buf->f_fsid.__val[0] = (int)(uint32_t)w[7];
    buf->f_fsid.__val[1] = (int)(uint32_t)(w[7] >> 32);
    buf->f_namelen = (unsigned long)w[8];
    buf->f_frsize = (unsigned long)w[9];
    buf->f_flags = (unsigned long)w[10];
}

static int statfs_result(__wasi_errno_t error, struct statfs *buf,
                         const uint64_t w[11]) {
    if (error != 0) {
        errno = __wasilibc_errno_from_wasi(error);
        return -1;
    }
    fill_statfs(buf, w);
    return 0;
}

int __fbx_statfs(const char *path, struct statfs *buf) {
    if (path[0] == '\0') {
        errno = ENOENT;
        return -1;
    }
    char *relative = NULL;
    size_t relative_len = 0;
    const char *abs;
    int dirfd = __wasilibc_find_relpath_alloc(path, &abs, &relative,
                                              &relative_len, 1);
    // No preopen covers the path: it names nothing, as stat() reports.
    if (dirfd == -1) {
        free(relative);
        errno = ENOENT;
        return -1;
    }
    uint64_t w[11];
    __wasi_errno_t error =
        __wasix_path_statfs(dirfd, relative, strlen(relative), w);
    free(relative);
    return statfs_result(error, buf, w);
}

int __fbx_fstatfs(int fd, struct statfs *buf) {
    if (fd < 0) {
        errno = EBADF;
        return -1;
    }
    uint64_t w[11];
    __wasi_errno_t error = __wasix_path_statfs(fd, "", 0, w);
    return statfs_result(error, buf, w);
}

extern __typeof(__fbx_statfs) statfs __attribute__((__weak__, alias("__fbx_statfs")));
extern __typeof(__fbx_fstatfs) fstatfs __attribute__((__weak__, alias("__fbx_fstatfs")));

static void fixup(struct statvfs *out, const struct statfs *in) {
    memset(out, 0, sizeof(*out));
    out->f_bsize = in->f_bsize;
    out->f_frsize = in->f_frsize ? in->f_frsize : in->f_bsize;
    out->f_blocks = in->f_blocks;
    out->f_bfree = in->f_bfree;
    out->f_bavail = in->f_bavail;
    out->f_files = in->f_files;
    out->f_ffree = in->f_ffree;
    out->f_favail = in->f_ffree;
    out->f_fsid = (unsigned long)(unsigned)in->f_fsid.__val[0];
    out->f_flag = in->f_flags;
    out->f_namemax = in->f_namelen;
}

int statvfs(const char *restrict path, struct statvfs *restrict buf) {
    struct statfs kbuf;
    if (__fbx_statfs(path, &kbuf) < 0)
        return -1;
    fixup(buf, &kbuf);
    return 0;
}

int fstatvfs(int fd, struct statvfs *buf) {
    struct statfs kbuf;
    if (__fbx_fstatfs(fd, &kbuf) < 0)
        return -1;
    fixup(buf, &kbuf);
    return 0;
}
