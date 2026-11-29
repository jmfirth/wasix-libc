/*
 * firebox#S7K: unshare(2). A Firebox process shares nothing with another
 * process (its descriptor table, cwd and SysV undo list are its own from
 * fork on), so for a single-threaded caller unsharing CLONE_FILES, CLONE_FS
 * or CLONE_SYSVSEM changes nothing, as on Linux, and succeeds. A
 * multi-threaded caller shares them with its threads, and giving one thread
 * a private copy is not something the host can do: ENOSYS. CLONE_THREAD,
 * CLONE_SIGHAND and CLONE_VM are EINVAL for a multi-threaded caller, as
 * Linux decides them. A new namespace needs CAP_SYS_ADMIN (or, for a user
 * namespace, a kernel and seccomp policy that grant it), which no Firebox
 * process holds: EPERM, the default container's answer (see mount.c).
 * Linux's checks run in this order: unknown bits, then sharing, then
 * privilege.
 */
#define _GNU_SOURCE
#include <sched.h>
#include <errno.h>
#include "libc.h"

#define FBX_UNSHARE_NS (CLONE_NEWNS | CLONE_NEWCGROUP | CLONE_NEWUTS | CLONE_NEWIPC | \
	CLONE_NEWUSER | CLONE_NEWPID | CLONE_NEWNET | CLONE_NEWTIME)
#define FBX_UNSHARE_OK (FBX_UNSHARE_NS | CLONE_FILES | CLONE_FS | CLONE_SYSVSEM | \
	CLONE_THREAD | CLONE_SIGHAND | CLONE_VM)

int unshare(int flags)
{
	if (flags & ~FBX_UNSHARE_OK) {
		errno = EINVAL;
		return -1;
	}
	if (libc.threads_minus_1) {
		if (flags & (CLONE_THREAD | CLONE_SIGHAND | CLONE_VM)) {
			errno = EINVAL;
			return -1;
		}
		if (flags & (CLONE_FILES | CLONE_FS)) {
			errno = ENOSYS;
			return -1;
		}
	}
	if (flags & FBX_UNSHARE_NS) {
		errno = EPERM;
		return -1;
	}
	return 0;
}
