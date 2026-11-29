/*
 * firebox#B16 L5 (#R5H): no filesystem-event source on the host, so fanotify
 * fails as on a kernel without CONFIG_FANOTIFY: ENOSYS.
 */
#include <sys/fanotify.h>
#include <errno.h>

int fanotify_init(unsigned flags, unsigned event_f_flags)
{
	errno = ENOSYS;
	return -1;
}

int fanotify_mark(int fanotify_fd, unsigned flags, unsigned long long mask, int dfd, const char *pathname)
{
	errno = ENOSYS;
	return -1;
}
