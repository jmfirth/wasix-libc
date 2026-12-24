#include <stdlib.h>

int mkstemp(char *template)
{
	return __mkostemps(template, 0, 0);
}

/* musl 1.2.4 dropped the 64 names from libc, because its dynamic linker finds
 * mkstemp for a program that asks for mkstemp64. Firebox's loader doesn't do that,
 * so the name stays exported here. */
weak_alias(mkstemp, mkstemp64);
