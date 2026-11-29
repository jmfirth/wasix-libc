/*
 * firebox#B16 L5 (#R5H): setfsuid/setfsgid. The host keeps no filesystem
 * uid apart from the effective one, so the fsuid is the euid (as on Linux
 * until something sets it) and cannot be changed. setfsuid(2) has no error
 * return: it always returns the previous fsuid, and a caller learns that a
 * change did not take by calling it again and seeing the old value, which is
 * exactly what happens here. Returning the euid and changing nothing is
 * therefore Linux's own failure report, not a claim of success.
 */
#include <sys/fsuid.h>
#include <unistd.h>

int setfsuid(uid_t uid)
{
	return geteuid();
}

int setfsgid(gid_t gid)
{
	return getegid();
}
