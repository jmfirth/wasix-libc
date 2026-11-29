/*
 * firebox#B16 L5 (#R5H): statfs reports the filesystem's type and live
 * capacity, and the host has no filesystem-statistics import to supply
 * either (class 4). Until it does, ENOSYS. (statvfs in this libc reports a
 * synthetic volume, a pre-#B16 decision recorded in cloudlibc's statvfs.c;
 * extending it here would also have to invent f_type.)
 */
#include <sys/statfs.h>
#include <errno.h>

int statfs(const char *path, struct statfs *buf)
{
	errno = ENOSYS;
	return -1;
}

int fstatfs(int fd, struct statfs *buf)
{
	errno = ENOSYS;
	return -1;
}
