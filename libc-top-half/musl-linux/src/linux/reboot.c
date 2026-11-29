/*
 * firebox#B16 L5 (#R5H): no process holds CAP_SYS_BOOT, which Linux checks
 * before the command: EPERM, as in a default container.
 */
#include <sys/reboot.h>
#include <errno.h>

int reboot(int type)
{
	errno = EPERM;
	return -1;
}
