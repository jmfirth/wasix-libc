/*
 * firebox#B16 L5 (#R5H): inotify needs a host filesystem-event source, which
 * the host does not have (class 4). Until it does, these fail as a Linux
 * kernel built without CONFIG_INOTIFY_USER fails them: ENOSYS, before any
 * argument is looked at. Programs probe exactly this (libuv, glib, watchman
 * and friends fall back to polling on ENOSYS); a descriptor that never
 * delivered an event would be a false success.
 */
#include <sys/inotify.h>
#include <errno.h>

int inotify_init(void)
{
	errno = ENOSYS;
	return -1;
}

int inotify_init1(int flags)
{
	errno = ENOSYS;
	return -1;
}

int inotify_add_watch(int fd, const char *pathname, uint32_t mask)
{
	errno = ENOSYS;
	return -1;
}

int inotify_rm_watch(int fd, int wd)
{
	errno = ENOSYS;
	return -1;
}
