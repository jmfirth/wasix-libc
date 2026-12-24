#include "stdio_impl.h"

int fgetpos(FILE *restrict f, fpos_t *restrict pos)
{
	off_t off = __ftello(f);
	if (off < 0) return -1;
	*(long long *)pos = off;
	return 0;
}

/* musl 1.2.4 dropped the 64 names from libc, because its dynamic linker finds
 * fgetpos for a program that asks for fgetpos64. Firebox's loader doesn't do that,
 * so the name stays exported here. */
weak_alias(fgetpos, fgetpos64);
