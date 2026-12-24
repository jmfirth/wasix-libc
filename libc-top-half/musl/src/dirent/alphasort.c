#include <string.h>
#include <dirent.h>

int alphasort(const struct dirent **a, const struct dirent **b)
{
	return strcoll((*a)->d_name, (*b)->d_name);
}

/* musl 1.2.4 dropped the 64 names from libc, because its dynamic linker finds
 * alphasort for a program that asks for alphasort64. Firebox's loader doesn't do that,
 * so the name stays exported here. */
weak_alias(alphasort, alphasort64);
