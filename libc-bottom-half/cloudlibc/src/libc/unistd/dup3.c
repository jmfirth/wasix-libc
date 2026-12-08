#include <wasi/api.h>
#include <wasi/libc.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>

#ifdef __linux__
// firebox#2XE: libc's own callers (freopen) use __dup3, and dup3 is its weak
// alias, as in upstream musl's src/unistd/dup3.c: a program that defines its
// own dup3 replaces the public name only.
int __dup3(int fd, int newfd, int flags) {
#else
int dup3(int fd, int newfd, int flags) {
#endif
    // POSIX/Linux: unlike dup2, dup3(fd, fd, ...) is an error.
    if (fd == newfd) {
        errno = EINVAL;
        return -1;
    }
    // Linux rejects any flag other than O_CLOEXEC.
    if (flags & ~O_CLOEXEC) {
        errno = EINVAL;
        return -1;
    }
    __wasi_errno_t error = __wasi_fd_renumber(fd, newfd);
    if (error != 0) {
        errno = __wasilibc_errno_from_wasi(error);
        return -1;
    }
    // The flags parameter was previously ignored entirely:
    // dup3(fd, newfd, O_CLOEXEC) returned a non-CLOEXEC fd, because
    // fd_renumber clears the bit (correct dup2 semantics) and nothing set
    // it afterwards — the duplicate then leaked into every spawned child
    // (firebox#ENM finding C3).
    if (flags & O_CLOEXEC) {
        error = __wasi_fd_fdflags_set(newfd, __WASI_FDFLAGSEXT_CLOEXEC);
        if (error != 0) {
            errno = __wasilibc_errno_from_wasi(error);
            return -1;
        }
    }
    return newfd;
}
#ifdef __linux__
extern __typeof(__dup3) dup3 __attribute__((__weak__, __alias__("__dup3")));
#endif
