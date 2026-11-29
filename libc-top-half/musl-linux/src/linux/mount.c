/*
 * firebox#B16 L5 (#R5H): no Firebox process holds CAP_SYS_ADMIN, the
 * capability mount and umount require; the sandbox's mount table is fixed by
 * the host before the first instruction. These fail as they fail for root in
 * a default container: EPERM, which Linux decides before it looks at the
 * target or the flags (MEASURED on both references: a missing target and
 * unknown umount2 flags are EPERM too).
 */
#include <sys/mount.h>
#include <errno.h>

int mount(const char *special, const char *dir, const char *fstype, unsigned long flags, const void *data)
{
	errno = EPERM;
	return -1;
}

int umount2(const char *special, int flags)
{
	errno = EPERM;
	return -1;
}

int umount(const char *special)
{
	return umount2(special, 0);
}
