/*
 * firebox#B16 L5 (#R5H): no process holds CAP_SYS_TTY_CONFIG: EPERM, as in
 * a default container.
 */
#define _GNU_SOURCE
#include <unistd.h>
#include <errno.h>

int vhangup(void)
{
	errno = EPERM;
	return -1;
}
