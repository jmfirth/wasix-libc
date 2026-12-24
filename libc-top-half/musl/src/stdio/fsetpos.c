#include "stdio_impl.h"

int fsetpos(FILE *f, const fpos_t *pos)
{
	return __fseeko(f, *(const long long *)pos, SEEK_SET);
}

/* musl 1.2.4 dropped the 64 names from libc, because its dynamic linker finds
 * fsetpos for a program that asks for fsetpos64. Firebox's loader doesn't do that,
 * so the name stays exported here. */
weak_alias(fsetpos, fsetpos64);
