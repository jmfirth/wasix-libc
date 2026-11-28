#include <sys/eventfd.h>
#include <unistd.h>
#include <errno.h>
#include <wasi/libc.h>
#ifdef __wasilibc_unmodified_upstream
#include "syscall.h"
#else
#include <wasi/api.h>
#ifdef __linux__
#include <fcntl.h>
#include <common/fbx_wire.h>
#endif
#endif

int eventfd(unsigned int count, int flags)
{
#ifdef __wasilibc_unmodified_upstream
	int r = __syscall(SYS_eventfd2, count, flags);
#ifdef SYS_eventfd
	if (r==-ENOSYS && !flags) r = __syscall(SYS_eventfd, count);
#endif
	return __syscall_ret(r);
#else
	int fd = -1;
#ifdef __linux__
	/* firebox#B16 L4b (census row eventfdflags TO): the host reads only
	 * SEMAPHORE, so NONBLOCK and CLOEXEC are applied here, as socket() does. */
	__wasi_eventfdflags_t wire;
	int guest_error = __fbx_wire_eventfdflags_to(flags, &wire);
	if (guest_error != 0) {
		errno = guest_error;
		return -1;
	}
	int r = __wasi_fd_event((uint64_t)count, wire, &fd);
#else
	int r = __wasi_fd_event((uint64_t)count, (uint16_t)flags, &fd);
#endif
	if (r != 0) {
		errno = __wasilibc_errno_from_wasi(r);
		return -1;
	}
#ifdef __linux__
	int fl;
	if (((flags & EFD_CLOEXEC) && fcntl(fd, F_SETFD, FD_CLOEXEC) < 0) ||
	    ((flags & EFD_NONBLOCK) &&
	     ((fl = fcntl(fd, F_GETFL)) < 0 || fcntl(fd, F_SETFL, fl | O_NONBLOCK) < 0))) {
		int saved = errno;
		close(fd);
		errno = saved;
		return -1;
	}
#endif
	return fd;
#endif
}

int eventfd_read(int fd, eventfd_t *value)
{
	return (sizeof(*value) == read(fd, value, sizeof(*value))) ? 0 : -1;
}

int eventfd_write(int fd, eventfd_t value)
{
	return (sizeof(value) == write(fd, &value, sizeof(value))) ? 0 : -1;
}
