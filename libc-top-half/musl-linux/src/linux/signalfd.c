/*
 * firebox#B16 L5 (#R5H): signalfd needs the host to expose a process's
 * pending blocked signals as a readable descriptor; it has no such source
 * (class 4). Until then this fails as a kernel without CONFIG_SIGNALFD:
 * ENOSYS. A descriptor that never became readable would be a false success.
 */
#include <sys/signalfd.h>
#include <errno.h>

int signalfd(int fd, const sigset_t *sigs, int flags)
{
	errno = ENOSYS;
	return -1;
}
