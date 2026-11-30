/*
 * firebox#S7K: setns(2). No descriptor here refers to a namespace (the host
 * has none to open, see unshare.c), so a valid fd is EINVAL, "fd does not
 * refer to a namespace", which is what Linux answers for any other open
 * file; an fd that is not open is EBADF, which Linux decides first.
 */
#define _GNU_SOURCE
#include <sched.h>
#include <fcntl.h>
#include <errno.h>

int setns(int fd, int nstype)
{
	(void)nstype;
	if (fcntl(fd, F_GETFD) < 0) {
		errno = EBADF;
		return -1;
	}
	errno = EINVAL;
	return -1;
}
