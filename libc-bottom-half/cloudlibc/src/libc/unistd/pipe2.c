#include <wasi/api.h>
#include <wasi/libc.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>

int pipe2(int fd[2], int flag)
{
	int fd1;
	int fd2;
#ifdef __linux__
    // firebox#B67 (SYS): pipe2(2) checks its arguments before it makes a
    // pipe. A flag outside O_CLOEXEC|O_NONBLOCK is EINVAL: the host has no
    // packet-mode pipe (O_DIRECT) or notification pipe, and ignoring the
    // flag made a pipe that is not the one asked for. Linux never maps page
    // 0, so a NULL array is EFAULT; in wasm address 0 is ordinary memory,
    // and the two descriptors were written there and leaked.
    if (flag & ~(O_CLOEXEC | O_NONBLOCK)) {
        errno = EINVAL;
        return -1;
    }
    if (!fd) {
        errno = EFAULT;
        return -1;
    }
#endif
    __wasi_errno_t error = __wasi_fd_pipe(&fd1, &fd2);
    if (error != 0) {
        errno = __wasilibc_errno_from_wasi(error);
        return -1;
    }

    // Set flags if requested
    if (flag & O_CLOEXEC) {
        if (fcntl(fd1, F_SETFD, FD_CLOEXEC) < 0 || fcntl(fd2, F_SETFD, FD_CLOEXEC) < 0) {
            int saved_errno = errno;
            close(fd1);
            close(fd2);
            errno = saved_errno;
            return -1;
        }
    }
    if (flag & O_NONBLOCK) {
        int flags1 = fcntl(fd1, F_GETFL);
        int flags2 = fcntl(fd2, F_GETFL);
        if (flags1 < 0 || flags2 < 0) {
            int saved_errno = errno;
            close(fd1);
            close(fd2);
            errno = saved_errno;
            return -1;
        }
        if (fcntl(fd1, F_SETFL, flags1 | O_NONBLOCK) < 0 ||
            fcntl(fd2, F_SETFL, flags2 | O_NONBLOCK) < 0) {
            int saved_errno = errno;
            close(fd1);
            close(fd2);
            errno = saved_errno;
            return -1;
        }
    }

    fd[0] = fd1;
	fd[1] = fd2;
    return 0;
}
