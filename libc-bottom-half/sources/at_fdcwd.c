// Handle AT_FDCWD and absolute paths for the *at functions.
//
// In the case of an AT_FDCWD file descriptor or an absolute path, call the
// corresponding non-`at` function. This will give it the host's directory
// argument for the current directory or the root (chdir.c) before translating it
// into the corresponding `__wasilibc_nocwd_*at` function, which then calls the
// appropriate WASI function.

#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <unistd.h>
#include <dirent.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <wasi/libc.h>
#include <wasi/libc-nocwd.h>
#ifdef __linux__

// firebox#R4G — Linux's pathname rules for the *at() family, which the
// WASI-shaped bodies below do not carry by themselves:
//
// - A NULL pathname is EFAULT: the kernel's copy-in faults. In wasm, address 0
//   is ordinary memory, so `pathname[0]` read whatever byte was there, and
//   NULL became "" (ENOENT where Linux says EFAULT), or, where the host takes
//   "" as the descriptor itself, a false success (linkat(fd, NULL, ...,
//   AT_EMPTY_PATH) made a link). MEASURED against Alpine (kernel 7.0).
// - AT_EMPTY_PATH with "" names dirfd itself (the cwd for AT_FDCWD); with any
//   other pathname the flag changes nothing. Linux honours it in fstatat,
//   statx, fchownat, faccessat (faccessat2), fchmodat (fchmodat2), utimensat
//   and linkat.
// - utimensat(fd, NULL, times, 0) sets fd's own times: musl's own futimens is
//   that call, and so is Rust's `filetime` on musl (every crate cargo unpacks).
//
// "dirfd itself" is reached the way the host can serve it exactly: a
// directory (an O_PATH one included) as "." below it, anything else through
// the descriptor's own call (futimens, fchown, fchmod), which the host
// refuses for an O_PATH descriptor (EBADF, as Linux's fd calls do).
#define FBX_PATH_FAULT(p) do { if ((p) == NULL) { errno = EFAULT; return -1; } } while (0)
#else
#define FBX_PATH_FAULT(p) do { } while (0)
#endif

// firebox#DSG: a negative number that is not AT_FDCWD is no descriptor (EBADF;
// Linux looks at an empty pathname first). It stops here, because the host has
// two negative directory arguments of its own (common/fbx_wire.h).
#define FBX_DIRFD(fd, p) do { \
    if ((fd) < 0) { errno = (p)[0] == '\0' ? ENOENT : EBADF; return -1; } \
} while (0)

int openat(int dirfd, const char *pathname, int flags, ...) {
    // firebox#HXN: capture and thread the create mode (WASI's openat is
    // nomode). For AT_FDCWD / absolute paths, forward through open(), which
    // resolves the preopen and applies the mode; for a real dirfd, apply the
    // mode against the already-relative path via the create-mode core.
    mode_t mode = 0;
    // F's FBX_VA_FLAGGED: Linux reads the mode for O_TMPFILE too.
    if ((flags & O_CREAT) || (flags & O_TMPFILE) == O_TMPFILE) {
        va_list ap;
        va_start(ap, flags);
        mode = va_arg(ap, mode_t);
        va_end(ap);
    }

    FBX_PATH_FAULT(pathname);
    if (dirfd == AT_FDCWD || pathname[0] == '/') {
        return open(pathname, flags, mode);
    }

    FBX_DIRFD(dirfd, pathname);
    return __wasilibc_nocwd_openat_mode(dirfd, pathname, flags, mode);
}

int symlinkat(const char *target, int dirfd, const char *linkpath) {
    FBX_PATH_FAULT(target);
    FBX_PATH_FAULT(linkpath);
    if (dirfd == AT_FDCWD || linkpath[0] == '/') {
        return symlink(target, linkpath);
    }

    FBX_DIRFD(dirfd, linkpath);
    return __wasilibc_nocwd_symlinkat(target, dirfd, linkpath);
}

ssize_t readlinkat(int dirfd, const char *__restrict pathname, char *__restrict buf, size_t bufsiz) {
    FBX_PATH_FAULT(pathname);
    if (dirfd == AT_FDCWD || pathname[0] == '/') {
        return readlink(pathname, buf, bufsiz);
    }

    FBX_DIRFD(dirfd, pathname);
    return __wasilibc_nocwd_readlinkat(dirfd, pathname, buf, bufsiz);
}

int mkdirat(int dirfd, const char *pathname, mode_t mode) {
    FBX_PATH_FAULT(pathname);
    if (dirfd == AT_FDCWD || pathname[0] == '/') {
        return mkdir(pathname, mode);
    }

    // firebox#HXN: honor the create mode on the relative-dirfd path too.
    FBX_DIRFD(dirfd, pathname);
    return __wasilibc_nocwd_mkdirat_mode(dirfd, pathname, mode);
}

DIR *opendirat(int dirfd, const char *path) {
    if (dirfd == AT_FDCWD || path[0] == '/') {
        return opendir(path);
    }

    if (dirfd < 0) {
        errno = path[0] == '\0' ? ENOENT : EBADF;
        return NULL;
    }
    return __wasilibc_nocwd_opendirat(dirfd, path);
}

int scandirat(int dirfd, const char *dirp, struct dirent ***namelist,
              int (*filter)(const struct dirent *),
              int (*compar)(const struct dirent **, const struct dirent **)) {
    if (dirfd == AT_FDCWD || dirp[0] == '/') {
        return scandir(dirp, namelist, filter, compar);
    }

    FBX_DIRFD(dirfd, dirp);
    return __wasilibc_nocwd_scandirat(dirfd, dirp, namelist, filter, compar);
}

int faccessat(int dirfd, const char *pathname, int mode, int flags) {
#ifdef __linux__
    // fs/open.c do_faccessat: mode and flags first, then the pathname.
    if ((mode & ~(F_OK | R_OK | W_OK | X_OK)) != 0 ||
        (flags & ~(AT_EACCESS | AT_SYMLINK_NOFOLLOW | AT_EMPTY_PATH)) != 0) {
        errno = EINVAL;
        return -1;
    }
    FBX_PATH_FAULT(pathname);
    if ((flags & AT_EMPTY_PATH) != 0) {
        flags &= ~AT_EMPTY_PATH;
        if (pathname[0] == '\0') {
            // The descriptor itself. A directory (or the cwd) is "." below
            // it, which the host evaluates exactly. Existence is fstat's
            // answer. A non-directory has no path the host's access check
            // can be asked about (it refuses ""), so R/W/X on one fails
            // EINVAL, as faccessat does on a Linux without faccessat2, never
            // a guessed answer.
            if (dirfd == AT_FDCWD)
                return __wasilibc_access(".", mode, flags);
            struct stat st;
            if (fstat(dirfd, &st) != 0)
                return -1;
            if (S_ISDIR(st.st_mode))
                return __wasilibc_nocwd_faccessat(dirfd, ".", mode, flags);
            if (mode == F_OK)
                return 0;
            errno = EINVAL;
            return -1;
        }
    }
#endif
    if (dirfd == AT_FDCWD || pathname[0] == '/') {
        return __wasilibc_access(pathname, mode, flags);
    }

    FBX_DIRFD(dirfd, pathname);
    return __wasilibc_nocwd_faccessat(dirfd, pathname, mode, flags);
}

int fstatat(int dirfd, const char *__restrict pathname, struct stat *__restrict statbuf, int flags) {
#ifdef __linux__
    // A NULL pathname with AT_EMPTY_PATH is "" since Linux 6.11, as statx
    // (src/fbx/statx.c) takes it; without the flag it is EFAULT.
    if (pathname == NULL && (flags & AT_EMPTY_PATH) != 0)
        pathname = "";
    FBX_PATH_FAULT(pathname);
    // firebox#B16 L7 — AT_EMPTY_PATH with an empty pathname is fstat of
    // dirfd itself (an O_PATH descriptor included; of the cwd for AT_FDCWD).
    // With a non-empty pathname the flag changes nothing.
    if ((flags & AT_EMPTY_PATH) != 0) {
        if (pathname[0] == '\0') {
            if ((flags & ~(AT_EMPTY_PATH | AT_SYMLINK_NOFOLLOW)) != 0) {
                errno = EINVAL;
                return -1;
            }
            if (dirfd == AT_FDCWD)
                return __wasilibc_stat(".", statbuf, flags & AT_SYMLINK_NOFOLLOW);
            return fstat(dirfd, statbuf);
        }
        flags &= ~AT_EMPTY_PATH;
    }
#endif
    if (dirfd == AT_FDCWD || pathname[0] == '/') {
        return __wasilibc_stat(pathname, statbuf, flags);
    }

    FBX_DIRFD(dirfd, pathname);
    return __wasilibc_nocwd_fstatat(dirfd, pathname, statbuf, flags);
}

#ifdef __linux__
static int fbx_utime_nsec_ok(long nsec) {
    return (nsec >= 0 && nsec <= 999999999) || nsec == UTIME_NOW || nsec == UTIME_OMIT;
}
#endif

int utimensat(int dirfd, const char *pathname, const struct timespec times[2], int flags) {
#ifdef __linux__
    // fs/utimes.c, in its order: both times UTIME_OMIT is success before the
    // pathname is even looked at; a bad tv_nsec is EINVAL; a NULL pathname
    // with a real dirfd is that descriptor (no flags allowed); then the
    // flags; then the path rules above.
    if (times != NULL) {
        if (times[0].tv_nsec == UTIME_OMIT && times[1].tv_nsec == UTIME_OMIT)
            return 0;
        if (!fbx_utime_nsec_ok(times[0].tv_nsec) || !fbx_utime_nsec_ok(times[1].tv_nsec)) {
            errno = EINVAL;
            return -1;
        }
    }
    if (pathname == NULL && dirfd != AT_FDCWD) {
        if (flags != 0) {
            errno = EINVAL;
            return -1;
        }
        return futimens(dirfd, times);
    }
    if ((flags & ~(AT_SYMLINK_NOFOLLOW | AT_EMPTY_PATH)) != 0) {
        errno = EINVAL;
        return -1;
    }
    FBX_PATH_FAULT(pathname);
    if ((flags & AT_EMPTY_PATH) != 0) {
        flags &= ~AT_EMPTY_PATH;
        if (pathname[0] == '\0') {
            if (dirfd == AT_FDCWD)
                return __wasilibc_utimens(".", times, flags);
            struct stat st;
            if (fstat(dirfd, &st) != 0)
                return -1;
            if (!S_ISDIR(st.st_mode))
                return futimens(dirfd, times);
            pathname = ".";
        }
    }
#endif
    if (dirfd == AT_FDCWD || pathname[0] == '/') {
        return __wasilibc_utimens(pathname, times, flags);
    }

    FBX_DIRFD(dirfd, pathname);
    return __wasilibc_nocwd_utimensat(dirfd, pathname, times, flags);
}

int linkat(int olddirfd, const char *oldpath, int newdirfd, const char *newpath, int flags) {
    FBX_PATH_FAULT(oldpath);
    FBX_PATH_FAULT(newpath);
    if ((olddirfd == AT_FDCWD || oldpath[0] == '/') &&
        (newdirfd == AT_FDCWD || newpath[0] == '/')) {
        return __wasilibc_link(oldpath, newpath, flags);
    }
    if (olddirfd == AT_FDCWD || oldpath[0] == '/') {
        FBX_DIRFD(newdirfd, newpath);
        return __wasilibc_link_newat(oldpath, newdirfd, newpath, flags);
    }
    if (newdirfd == AT_FDCWD || newpath[0] == '/') {
        FBX_DIRFD(olddirfd, oldpath);
        return __wasilibc_link_oldat(olddirfd, oldpath, newpath, flags);
    }

    FBX_DIRFD(olddirfd, oldpath);
    FBX_DIRFD(newdirfd, newpath);
    return __wasilibc_nocwd_linkat(olddirfd, oldpath, newdirfd, newpath, flags);
}

int renameat(int olddirfd, const char *oldpath, int newdirfd, const char *newpath) {
    FBX_PATH_FAULT(oldpath);
    FBX_PATH_FAULT(newpath);
    if ((olddirfd == AT_FDCWD || oldpath[0] == '/') &&
        (newdirfd == AT_FDCWD || newpath[0] == '/')) {
        return rename(oldpath, newpath);
    }
    if (olddirfd == AT_FDCWD || oldpath[0] == '/') {
        FBX_DIRFD(newdirfd, newpath);
        return __wasilibc_rename_newat(oldpath, newdirfd, newpath);
    }
    if (newdirfd == AT_FDCWD || newpath[0] == '/') {
        FBX_DIRFD(olddirfd, oldpath);
        return __wasilibc_rename_oldat(olddirfd, oldpath, newpath);
    }

    FBX_DIRFD(olddirfd, oldpath);
    FBX_DIRFD(newdirfd, newpath);
    return __wasilibc_nocwd_renameat(olddirfd, oldpath, newdirfd, newpath);
}

int __wasilibc_unlinkat(int dirfd, const char *path) {
    FBX_PATH_FAULT(path);
    if (dirfd == AT_FDCWD || path[0] == '/') {
        return unlink(path);
    }

    FBX_DIRFD(dirfd, path);
    return __wasilibc_nocwd___wasilibc_unlinkat(dirfd, path);
}

int __wasilibc_rmdirat(int dirfd, const char *path) {
    FBX_PATH_FAULT(path);
    if (dirfd == AT_FDCWD || path[0] == '/') {
        return rmdir(path);
    }

    FBX_DIRFD(dirfd, path);
    return __wasilibc_nocwd___wasilibc_rmdirat(dirfd, path);
}
