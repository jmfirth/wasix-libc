#define _GNU_SOURCE
#include <netdb.h>
#include <errno.h>

struct servent *getservbyport(int port, const char *prots)
{
#ifndef __linux__ // as getnameinfo.c says
	errno = ENOTSUP;
	return 0;
#else
	static struct servent se;
	static long buf[32/sizeof(long)];
	struct servent *res;
	if (getservbyport_r(port, prots, &se, (void *)buf, sizeof buf, &res))
		return 0;
	return &se;
#endif
}
