/*
 * firebox#S7K: memfd_create(2). An anonymous, sealable, file-backed memory
 * object needs a host capability this substrate does not have (a regular
 * file in /tmp would be visible, need a writable /tmp, and could not honour
 * MFD_ALLOW_SEALING's F_ADD_SEALS). Until it does, the call fails as on a
 * kernel without it: ENOSYS, which glibc and systemd callers fall back on.
 * Defined, so a program that finds it at configure time (CPython does)
 * links, and learns at run time.
 */
#define _GNU_SOURCE 1
#include <sys/mman.h>
#include <errno.h>

int memfd_create(const char *name, unsigned flags)
{
	(void)name;
	(void)flags;
	errno = ENOSYS;
	return -1;
}
