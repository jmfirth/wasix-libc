#include <unistd.h>
#include <errno.h>
#ifdef __wasilibc_unmodified_upstream
#include "syscall.h"
#endif

/*
 * firebox#Y42 (guest half of the #HS6 pgid ABI) -- getpgrp ASKS THE HOST.
 *
 * This file used to DEFINE `__wasilibc_pgrp`, the userspace global that stood
 * in for a process-group model the guest could not see. That model has existed
 * host-side since firebox#1HE and is now reachable (`proc_get_pgid`), so
 * getpgrp() is simply `getpgid(0)` -- the definition upstream musl uses, and
 * the relationship POSIX specifies.
 *
 * The terminal's foreground group is another thing and the host's as well:
 * see tcgetpgrp.c (firebox#M2Q).
 *
 * POSIX gives getpgrp() no error return, and the host's `proc_get_pgid` cannot
 * fail for the `pid == 0` (caller) form -- the caller trivially exists -- so
 * getpgid(0) here is total. If it ever were not, it would report -1/errno
 * rather than invent a pgid.
 */

/* Nothing reads it any more. Shared libcs of this name have exported it since #388,
 * and a new build under an old name keeps every name the old one had (firebox#R5M). */
int __wasilibc_pgrp;

pid_t getpgrp(void)
{
#ifdef __wasilibc_unmodified_upstream
	return __syscall(SYS_getpgid, 0);
#else
	return getpgid(0);
#endif
}
