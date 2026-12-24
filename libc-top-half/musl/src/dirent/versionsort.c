#define _GNU_SOURCE
#include <string.h>
#include <dirent.h>

int versionsort(const struct dirent **a, const struct dirent **b)
{
	return strverscmp((*a)->d_name, (*b)->d_name);
}

/* musl 1.2.4 dropped the 64 names from libc, because its dynamic linker finds
 * versionsort for a program that asks for versionsort64. Firebox's loader doesn't do that,
 * so the name stays exported here. */
#undef versionsort64
weak_alias(versionsort, versionsort64);
