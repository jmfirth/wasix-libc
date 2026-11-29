/*
 * firebox#S7K: mlock2(2). MLOCK_ONFAULT only asks that pages be locked as
 * they are faulted in rather than at once; this substrate's memory is never
 * paged out, so either way the range is what mlock() makes it. Any other
 * flag is EINVAL, as on Linux.
 */
#define _GNU_SOURCE 1
#include <sys/mman.h>
#include <errno.h>

int mlock2(const void *addr, size_t len, unsigned flags)
{
	if (flags & ~MLOCK_ONFAULT) {
		errno = EINVAL;
		return -1;
	}
	return mlock(addr, len);
}
