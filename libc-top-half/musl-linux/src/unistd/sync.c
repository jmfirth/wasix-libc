/*
 * firebox#B16 L5 (#R5H): sync() and syncfs().
 *
 * The host has no "flush every filesystem" import; what it has is fd_sync on
 * a descriptor. sync() therefore flushes every descriptor this process holds
 * open. That covers every file whose dirty data this process can still
 * reach, but not data written through descriptors already closed (by this
 * process or another), which sits in the host's page cache until the host
 * flushes it: a host-wide sync import is the class-4 remainder. sync() has
 * no failure channel, so the gap cannot be reported through it.
 *
 * syncfs(fd) validates the descriptor (EBADF) and does the same.
 */
#define _GNU_SOURCE
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/resource.h>

void sync(void)
{
	int e = errno;
	struct rlimit rl;
	long n = 1024;
	if (!getrlimit(RLIMIT_NOFILE, &rl) && rl.rlim_cur != RLIM_INFINITY) n = rl.rlim_cur;
	for (long fd = 0; fd < n; fd++)
		if (fcntl(fd, F_GETFD) >= 0) fsync(fd);
	errno = e;
}

int syncfs(int fd)
{
	if (fcntl(fd, F_GETFD) < 0) return -1;
	sync();
	return 0;
}
