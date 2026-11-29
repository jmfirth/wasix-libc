/*
 * firebox#B16 L5 (#R5H): the host owns the node name and domain name (there
 * is no host import that sets either), and no process holds CAP_SYS_ADMIN,
 * which Linux checks before the length: EPERM, as in a default container.
 */
#define _GNU_SOURCE
#include <unistd.h>
#include <errno.h>

int sethostname(const char *name, size_t len)
{
	errno = EPERM;
	return -1;
}

int setdomainname(const char *name, size_t len)
{
	errno = EPERM;
	return -1;
}
