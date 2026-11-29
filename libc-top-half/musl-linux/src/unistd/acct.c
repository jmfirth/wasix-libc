/*
 * firebox#B16 L5 (#R5H): there is no process accounting, and no process
 * holds CAP_SYS_PACCT, which Linux checks first: EPERM, as in a default
 * container, for acct(NULL) as well.
 */
#define _GNU_SOURCE
#include <unistd.h>
#include <errno.h>

int acct(const char *filename)
{
	errno = EPERM;
	return -1;
}
