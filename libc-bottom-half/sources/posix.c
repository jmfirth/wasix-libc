//! POSIX-like functions supporting absolute path arguments, implemented in
//! terms of `*at`-style functions and the host's own directory arguments for
//! the root and the current directory (common/fbx_wire.h).

#include <errno.h>
#include <dirent.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utime.h>
#include <wasi/api.h>
#include <wasi/libc.h>
#include <wasi/libc-nocwd.h>
#include <common/fbx_wire.h>

// firebox#6ZB: every call here hands the caller's own pathname to the host. No
// copy of it may be kept in between: a signal handler runs at the host call's
// entry, before the host has read the name, and may make a call with a pathname
// itself. A copy in a per-thread buffer was then the handler's name (unlink
// deleted the handler's file), and the malloc that grew the buffer waited for
// ever where the handler had interrupted malloc. Most of these functions are
// async-signal-safe (POSIX 2.4.3).

static int validate_access_pathname(const char *path, int mode, int flags) {
    if ((mode & ~(F_OK | R_OK | W_OK | X_OK)) != 0 ||
        (flags & ~(AT_EACCESS | AT_SYMLINK_NOFOLLOW)) != 0) {
        errno = EINVAL;
        return -1;
    }
    if (path[0] == '\0') {
        errno = ENOENT;
        return -1;
    }
    return 0;
}

int open(const char *path, int oflag, ...) {
    // Capture the varargs mode (meaningful only when the open may create) and
    // pass it to the runtime, which applies it in the create (firebox#DNG/#J04).
    mode_t mode = 0;
    // F's FBX_VA_FLAGGED: Linux reads the mode for O_TMPFILE too.
    if ((oflag & O_CREAT) || (oflag & O_TMPFILE) == O_TMPFILE) {
        va_list ap;
        va_start(ap, oflag);
        mode = va_arg(ap, mode_t);
        va_end(ap);
    }

    int dirfd = __wasilibc_path_dirfd(path);
    if (dirfd == -1)
        return -1;

    return __wasilibc_nocwd_openat_mode(dirfd, path, oflag, mode);
}

// See the documentation in libc.h
int __wasilibc_open_nomode(const char *path, int oflag) {
    int dirfd = __wasilibc_path_dirfd(path);
    if (dirfd == -1)
        return -1;

    return __wasilibc_nocwd_openat_nomode(dirfd, path, oflag);
}

int access(const char *path, int amode) {
    // Preserve the caller's pathname before preopen resolution: make_absolute()
    // maps an empty string to the cwd for APIs where that is useful internally,
    // but Linux access(2) requires ENOENT for an empty public pathname.
    if (validate_access_pathname(path, amode, 0) != 0)
        return -1;

    int dirfd = __wasilibc_path_dirfd(path);
    if (dirfd == -1)
        return -1;

    return __wasilibc_nocwd_faccessat(dirfd, path, amode, 0);
}

ssize_t readlink(
    const char *restrict path,
    char *restrict buf,
    size_t bufsize)
{
    int dirfd = __wasilibc_path_dirfd(path);
    if (dirfd == -1)
        return -1;

    return __wasilibc_nocwd_readlinkat(dirfd, path, buf, bufsize);
}

int stat(const char *restrict path, struct stat *restrict buf) {
    int dirfd = __wasilibc_path_dirfd(path);
    if (dirfd == -1)
        return -1;

    return __wasilibc_nocwd_fstatat(dirfd, path, buf, 0);
}

int lstat(const char *restrict path, struct stat *restrict buf) {
    int dirfd = __wasilibc_path_dirfd(path);
    if (dirfd == -1)
        return -1;

    return __wasilibc_nocwd_fstatat(dirfd, path, buf, AT_SYMLINK_NOFOLLOW);
}

int utime(const char *path, const struct utimbuf *times) {
    int dirfd = __wasilibc_path_dirfd(path);
    if (dirfd == -1)
        return -1;

    return __wasilibc_nocwd_utimensat(
             dirfd, path,
                     times ? ((struct timespec [2]) {
                                 { .tv_sec = times->actime },
                                 { .tv_sec = times->modtime }
                             })
                           : NULL,
                     0);
}

int utimes(const char *path, const struct timeval times[2]) {
    int dirfd = __wasilibc_path_dirfd(path);
    if (dirfd == -1)
        return -1;

    return __wasilibc_nocwd_utimensat(
             dirfd, path,
                     times ? ((struct timespec [2]) {
                                 { .tv_sec = times[0].tv_sec,
				   .tv_nsec = times[0].tv_usec * 1000 },
                                 { .tv_sec = times[1].tv_sec,
				   .tv_nsec = times[1].tv_usec * 1000 },
                             })
                           : NULL,
                     0);
}

int unlink(const char *path) {
    int dirfd = __wasilibc_path_dirfd(path);
    if (dirfd == -1)
        return -1;

    // `unlinkat` imports `__wasi_path_remove_directory` even when
    // `AT_REMOVEDIR` isn't passed. Instead, use a specialized function which
    // just imports `__wasi_path_unlink_file`.
    return __wasilibc_nocwd___wasilibc_unlinkat(dirfd, path);
}

int rmdir(const char *path) {
    int dirfd = __wasilibc_path_dirfd(path);
    if (dirfd == -1)
        return -1;

    return __wasilibc_nocwd___wasilibc_rmdirat(dirfd, path);
}

int remove(const char *path) {
    int dirfd = __wasilibc_path_dirfd(path);
    if (dirfd == -1)
        return -1;

    // First try to remove it as a file.
    int r = __wasilibc_nocwd___wasilibc_unlinkat(dirfd, path);
    if (r != 0 && (errno == EISDIR || errno == ENOENT)) {
        // That failed, but it might be a directory.
        r = __wasilibc_nocwd___wasilibc_rmdirat(dirfd, path);

        // If it isn't a directory, we lack capabilities to remove it as a file.
        if (errno == ENOTDIR)
            errno = ENOENT;
    }
    return r;
}

int mkdir(const char *path, mode_t mode) {
    int dirfd = __wasilibc_path_dirfd(path);
    if (dirfd == -1)
        return -1;

    return __wasilibc_nocwd_mkdirat_mode(dirfd, path, mode);
}

mode_t umask(mode_t mode) {
    // firebox#DNG: the mask lives in the runtime (proc_umask), as Linux's lives
    // in the kernel, so it survives exec and posix_spawn and reaches the creates
    // that pass no mode (fopen, bind, mknod). POSIX: only the low 0777 bits are
    // used, and umask() returns the previous mask; it cannot fail.
    uint32_t old = 0;
    (void)__wasix_proc_umask((uint32_t)(mode & 0777), &old);
    return (mode_t)(old & 0777);
}

int chmod(const char *path, mode_t mode) {
    return fchmodat(AT_FDCWD, path, mode, 0);
}

int fchmod(int fd, mode_t mode) {
    __wasi_errno_t error = __wasix_fd_chmod(fd, (uint32_t)mode);
    if (error != 0) {
        errno = __wasilibc_errno_from_wasi(error);
        return -1;
    }
    return 0;
}

int fchmodat(int fd, const char *path, mode_t mode, int flag) {
#ifdef __linux__
    // firebox#R4G — fchmodat2's flags (Linux 6.6; musl tries it first): with
    // AT_EMPTY_PATH, "" is fd itself (the cwd for AT_FDCWD), and any other
    // pathname ignores the flag. A NULL pathname is EFAULT (at_fdcwd.c).
    if (flag & ~(AT_SYMLINK_NOFOLLOW | AT_EMPTY_PATH)) {
        errno = EINVAL;
        return -1;
    }
    if (path == NULL) {
        errno = EFAULT;
        return -1;
    }
    if (flag & AT_EMPTY_PATH) {
        flag &= ~AT_EMPTY_PATH;
        if (path[0] == '\0') {
            // fd itself: a directory as "." below it, anything else through
            // the descriptor's own call (at_fdcwd.c says why).
            if (fd != AT_FDCWD) {
                struct stat st;
                if (fstat(fd, &st) != 0)
                    return -1;
                if (!S_ISDIR(st.st_mode))
                    return fchmod(fd, mode);
            }
            path = ".";
        }
    }
#else
    // Reject unknown flags per POSIX.
    if (flag & ~AT_SYMLINK_NOFOLLOW) {
        errno = EINVAL;
        return -1;
    }
#endif
    // AT_FDCWD and an absolute path have their own directory argument (chdir.c);
    // no other negative number is one.
    if (fd == AT_FDCWD || (path != NULL && path[0] == '/')) {
        fd = __wasilibc_path_dirfd(path);
        if (fd == -1)
            return -1;
    } else if (fd < 0) {
        errno = path[0] == '\0' ? ENOENT : EBADF;
        return -1;
    }
    size_t path_len = strlen(path);
    __wasi_errno_t error = (flag & AT_SYMLINK_NOFOLLOW)
        ? __wasix_path_lchmod(fd, path, path_len, (uint32_t)mode)
        : __wasix_path_chmod(fd, path, path_len, (uint32_t)mode);
    if (error != 0) {
        errno = __wasilibc_errno_from_wasi(error);
        return -1;
    }
    return 0;
}

int lchmod(const char *path, mode_t mode) {
    return fchmodat(AT_FDCWD, path, mode, AT_SYMLINK_NOFOLLOW);
}

// firebox#2E2 — the chown(2) family. These REPLACE the musl upstream
// unistd/{chown,fchown,fchownat,lchown}.c (removed from the Makefile), which
// issued a SYS_fchownat the WASIX/Firebox runtime does not provide. They mirror
// the chmod family above: resolve the guest path to a preopen dirfd + relative
// path (WASIX has no kernel CWD) and forward to the Firebox WASIX imports, which
// write the stored owner and enforce the POSIX ownership-change privilege rule
// in the runtime. A `(uid_t)-1` / `(gid_t)-1` marshals as 0xFFFFFFFF and the
// host decodes it to the "leave this field unchanged" sentinel.
int chown(const char *path, uid_t owner, gid_t group) {
    return fchownat(AT_FDCWD, path, owner, group, 0);
}

int fchown(int fd, uid_t owner, gid_t group) {
    __wasi_errno_t error = __wasix_fd_chown(fd, (uint32_t)owner, (uint32_t)group);
    if (error != 0) {
        errno = __wasilibc_errno_from_wasi(error);
        return -1;
    }
    return 0;
}

int fchownat(int fd, const char *path, uid_t owner, gid_t group, int flag) {
#ifdef __linux__
    // firebox#R4G — Linux's fchownat takes AT_EMPTY_PATH: "" is fd itself
    // (the cwd for AT_FDCWD), and any other pathname ignores the flag. A
    // NULL pathname is EFAULT (at_fdcwd.c).
    if (flag & ~(AT_SYMLINK_NOFOLLOW | AT_EMPTY_PATH)) {
        errno = EINVAL;
        return -1;
    }
    if (path == NULL) {
        errno = EFAULT;
        return -1;
    }
    if (flag & AT_EMPTY_PATH) {
        flag &= ~AT_EMPTY_PATH;
        if (path[0] == '\0') {
            // fd itself: a directory as "." below it, anything else through
            // the descriptor's own call (at_fdcwd.c says why).
            if (fd != AT_FDCWD) {
                struct stat st;
                if (fstat(fd, &st) != 0)
                    return -1;
                if (!S_ISDIR(st.st_mode))
                    return fchown(fd, owner, group);
            }
            path = ".";
        }
    }
#else
    // Reject unknown flags per POSIX (mirrors fchmodat). AT_EMPTY_PATH is not
    // handled here; a chown of an fd itself goes through fchown().
    if (flag & ~AT_SYMLINK_NOFOLLOW) {
        errno = EINVAL;
        return -1;
    }
#endif
    // AT_FDCWD and an absolute path have their own directory argument (chdir.c);
    // no other negative number is one.
    if (fd == AT_FDCWD || (path != NULL && path[0] == '/')) {
        fd = __wasilibc_path_dirfd(path);
        if (fd == -1)
            return -1;
    } else if (fd < 0) {
        errno = path[0] == '\0' ? ENOENT : EBADF;
        return -1;
    }
    size_t path_len = strlen(path);
    __wasi_errno_t error = (flag & AT_SYMLINK_NOFOLLOW)
        ? __wasix_path_lchown(fd, path, path_len, (uint32_t)owner, (uint32_t)group)
        : __wasix_path_chown(fd, path, path_len, (uint32_t)owner, (uint32_t)group);
    if (error != 0) {
        errno = __wasilibc_errno_from_wasi(error);
        return -1;
    }
    return 0;
}

int lchown(const char *path, uid_t owner, gid_t group) {
    return fchownat(AT_FDCWD, path, owner, group, AT_SYMLINK_NOFOLLOW);
}

DIR *opendir(const char *dirname) {
    int dirfd = __wasilibc_path_dirfd(dirname);
    if (dirfd == -1)
        return NULL;

    return __wasilibc_nocwd_opendirat(dirfd, dirname);
}

int scandir(
    const char *restrict dir,
    struct dirent ***restrict namelist,
    int (*filter)(const struct dirent *),
    int (*compar)(const struct dirent **, const struct dirent **)
) {
    int dirfd = __wasilibc_path_dirfd(dir);
    if (dirfd == -1)
        return -1;

    return __wasilibc_nocwd_scandirat(dirfd, dir, namelist, filter, compar);
}

int symlink(const char *target, const char *linkpath) {
    int dirfd = __wasilibc_path_dirfd(linkpath);
    if (dirfd == -1)
        return -1;

    return __wasilibc_nocwd_symlinkat(target, dirfd, linkpath);
}

int link(const char *old, const char *new) {
    int old_dirfd = __wasilibc_path_dirfd(old);
    if (old_dirfd == -1)
        return -1;
    int new_dirfd = __wasilibc_path_dirfd(new);
    if (new_dirfd == -1)
        return -1;

    return __wasilibc_nocwd_linkat(old_dirfd, old, new_dirfd, new, 0);
}

int rename(const char *old, const char *new) {
    int old_dirfd = __wasilibc_path_dirfd(old);
    if (old_dirfd == -1)
        return -1;
    int new_dirfd = __wasilibc_path_dirfd(new);
    if (new_dirfd == -1)
        return -1;

    return __wasilibc_nocwd_renameat(old_dirfd, old, new_dirfd, new);
}

// Like `access`, but with `faccessat`'s flags argument.
int
__wasilibc_access(const char *path, int mode, int flags)
{
    // Validate first so invalid modes/flags retain Linux's EINVAL precedence.
    if (validate_access_pathname(path, mode, flags) != 0)
        return -1;

    int dirfd = __wasilibc_path_dirfd(path);
    if (dirfd == -1)
        return -1;

    return __wasilibc_nocwd_faccessat(dirfd, path,
                                      mode, flags);
}

// Like `utimensat`, but without the `at` part.
int
__wasilibc_utimens(const char *path, const struct timespec times[2], int flags)
{
    int dirfd = __wasilibc_path_dirfd(path);
    if (dirfd == -1)
        return -1;

    return __wasilibc_nocwd_utimensat(dirfd, path,
                                      times, flags);
}

// Like `stat`, but with `fstatat`'s flags argument.
int
__wasilibc_stat(const char *__restrict path, struct stat *__restrict st, int flags)
{
    int dirfd = __wasilibc_path_dirfd(path);
    if (dirfd == -1)
        return -1;

    return __wasilibc_nocwd_fstatat(dirfd, path, st, flags);
}

// Like `link`, but with `linkat`'s flags argument.
int
__wasilibc_link(const char *oldpath, const char *newpath, int flags)
{
    int old_dirfd = __wasilibc_path_dirfd(oldpath);
    if (old_dirfd == -1)
        return -1;
    int new_dirfd = __wasilibc_path_dirfd(newpath);
    if (new_dirfd == -1)
        return -1;

    return __wasilibc_nocwd_linkat(old_dirfd, oldpath, new_dirfd, newpath, flags);
}

// Like `__wasilibc_link`, but oldpath is relative to olddirfd.
int
__wasilibc_link_oldat(int olddirfd, const char *oldpath, const char *newpath, int flags)
{
    int new_dirfd = __wasilibc_path_dirfd(newpath);
    if (new_dirfd == -1)
        return -1;

    return __wasilibc_nocwd_linkat(olddirfd, oldpath,
                                   new_dirfd, newpath,
                                   flags);
}

// Like `__wasilibc_link`, but newpath is relative to newdirfd.
int
__wasilibc_link_newat(const char *oldpath, int newdirfd, const char *newpath, int flags)
{
    int old_dirfd = __wasilibc_path_dirfd(oldpath);
    if (old_dirfd == -1)
        return -1;

    return __wasilibc_nocwd_linkat(old_dirfd, oldpath,
                                   newdirfd, newpath,
                                   flags);
}

// Like `rename`, but from is relative to fromdirfd.
int
__wasilibc_rename_oldat(int fromdirfd, const char *from, const char *to)
{
    int to_dirfd = __wasilibc_path_dirfd(to);
    if (to_dirfd == -1)
        return -1;

    return __wasilibc_nocwd_renameat(fromdirfd, from, to_dirfd, to);
}

// Like `rename`, but to is relative to todirfd.
int
__wasilibc_rename_newat(const char *from, int todirfd, const char *to)
{
    int from_dirfd = __wasilibc_path_dirfd(from);
    if (from_dirfd == -1)
        return -1;

    return __wasilibc_nocwd_renameat(from_dirfd, from, todirfd, to);
}
