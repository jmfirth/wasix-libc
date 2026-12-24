#define _BSD_SOURCE
#include <stdlib.h>

int mkstemps(char *template, int len)
{
	return __mkostemps(template, len, 0);
}

/* musl 1.2.4 dropped the 64 names from libc, because its dynamic linker finds
 * mkstemps for a program that asks for mkstemps64. Firebox's loader doesn't do that,
 * so the name stays exported here. */
weak_alias(mkstemps, mkstemps64);
