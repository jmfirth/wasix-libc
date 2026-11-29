/*
 * firebox#B16 L5 (#R5H): changing a process's root directory needs the host
 * VFS to re-root path resolution for that process and its descendants, and
 * the host has no such import (class 4). Until it does, ENOSYS: unlike mount,
 * chroot is something a container's root may do (CAP_SYS_CHROOT), so
 * claiming a missing privilege would be the wrong story.
 */
#define _GNU_SOURCE
#include <unistd.h>
#include <errno.h>

int chroot(const char *path)
{
	errno = ENOSYS;
	return -1;
}
