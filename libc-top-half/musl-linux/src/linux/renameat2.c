/*
 * firebox#B16 L5 (#R5H): renameat2 with flags 0 is renameat. The host's
 * path_rename has no flags, and RENAME_NOREPLACE, RENAME_EXCHANGE and
 * RENAME_WHITEOUT are atomic properties a check-then-rename cannot provide,
 * so they fail as on a Linux filesystem that does not support the flag:
 * EINVAL, after the checks Linux makes first (an invalid combination is
 * EINVAL, a missing source ENOENT, an existing target under NOREPLACE
 * EEXIST). tempfile-style callers fall back to link+unlink on this EINVAL.
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <errno.h>

int renameat2(int oldfd, const char *old, int newfd, const char *new, unsigned flags)
{
	struct stat st;
	if (!flags) return renameat(oldfd, old, newfd, new);
	if (flags & ~(RENAME_NOREPLACE | RENAME_EXCHANGE | RENAME_WHITEOUT) ||
	    ((flags & (RENAME_NOREPLACE | RENAME_WHITEOUT)) && (flags & RENAME_EXCHANGE))) {
		errno = EINVAL;
		return -1;
	}
	if (fstatat(oldfd, old, &st, AT_SYMLINK_NOFOLLOW)) return -1;
	if (fstatat(newfd, new, &st, AT_SYMLINK_NOFOLLOW)) {
		if (errno != ENOENT) return -1;
		if (flags & RENAME_EXCHANGE) return -1;
	} else if (flags & RENAME_NOREPLACE) {
		errno = EEXIST;
		return -1;
	}
	errno = EINVAL;
	return -1;
}
