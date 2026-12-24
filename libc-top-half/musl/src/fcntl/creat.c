#include <fcntl.h>

int creat(const char *filename, mode_t mode)
{
	return open(filename, O_CREAT|O_WRONLY|O_TRUNC, mode);
}

/* musl 1.2.4 dropped the 64 names from libc, because its dynamic linker finds
 * creat for a program that asks for creat64. Firebox's loader doesn't do that,
 * so the name stays exported here. */
weak_alias(creat, creat64);
