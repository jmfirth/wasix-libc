/*
 * firebox#B16 L5 (#R5H): readahead is posix_fadvise(WILLNEED) behind the
 * checks Linux makes (the descriptor must be open for reading, EBADF, and be
 * a regular file, EINVAL). Its effect is on the page cache only, which no
 * program can observe, so delegating the hint to fd_advise is the whole
 * semantics.
 */
#define _GNU_SOURCE
#include <fcntl.h>
#include <sys/stat.h>
#include <errno.h>

ssize_t readahead(int fd, off_t pos, size_t len)
{
	int fl = fcntl(fd, F_GETFL);
	struct stat st;
	if (fl < 0) return -1;
	if ((fl & O_ACCMODE) == O_WRONLY) {
		errno = EBADF;
		return -1;
	}
	if (fstat(fd, &st)) return -1;
	if (!S_ISREG(st.st_mode)) {
		errno = EINVAL;
		return -1;
	}
	posix_fadvise(fd, pos, len, POSIX_FADV_WILLNEED);
	return 0;
}
