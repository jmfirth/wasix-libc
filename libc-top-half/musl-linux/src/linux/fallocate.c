/*
 * firebox#B16 L5 (#R5H): fallocate mode 0 is posix_fallocate (the
 * fd_allocate import: the range is allocated and the size extended). The
 * other modes (KEEP_SIZE, PUNCH_HOLE, COLLAPSE/ZERO/INSERT_RANGE, UNSHARE)
 * need host operations fd_allocate does not express, so they fail
 * EOPNOTSUPP, Linux's answer for a mode the filesystem does not support.
 * The checks run in vfs_fallocate's order.
 */
#define _GNU_SOURCE
#include <fcntl.h>
#include <sys/stat.h>
#include <errno.h>

int fallocate(int fd, int mode, off_t base, off_t len)
{
	int fl = fcntl(fd, F_GETFL);
	struct stat st;
	if (fl < 0) return -1;
	if (base < 0 || len <= 0) {
		errno = EINVAL;
		return -1;
	}
	if (mode != 0) {
		errno = EOPNOTSUPP;
		return -1;
	}
	if ((fl & O_ACCMODE) == O_RDONLY) {
		errno = EBADF;
		return -1;
	}
	if (fstat(fd, &st)) return -1;
	if (S_ISFIFO(st.st_mode)) {
		errno = ESPIPE;
		return -1;
	}
	if (S_ISDIR(st.st_mode)) {
		errno = EISDIR;
		return -1;
	}
	if (!S_ISREG(st.st_mode) && !S_ISBLK(st.st_mode)) {
		errno = ENODEV;
		return -1;
	}
	int r = posix_fallocate(fd, base, len);
	if (r) {
		errno = r;
		return -1;
	}
	return 0;
}
