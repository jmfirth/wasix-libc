/*
 * firebox#B16 L5 (#R5H): the VFS keeps no disk quotas, so quotactl fails as
 * on a kernel without CONFIG_QUOTACTL: ENOSYS.
 */
#include <sys/quota.h>
#include <errno.h>

int quotactl(int cmd, const char *special, int id, char *addr)
{
	errno = ENOSYS;
	return -1;
}
