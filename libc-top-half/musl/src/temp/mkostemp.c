#define _BSD_SOURCE
#include <stdlib.h>

int mkostemp(char *template, int flags)
{
	return __mkostemps(template, 0, flags);
}

/* musl 1.2.4 dropped the 64 names from libc, because its dynamic linker finds
 * mkostemp for a program that asks for mkostemp64. Firebox's loader doesn't do that,
 * so the name stays exported here. */
weak_alias(mkostemp, mkostemp64);
