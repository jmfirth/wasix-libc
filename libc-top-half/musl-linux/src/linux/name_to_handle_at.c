/*
 * firebox#B16 L5 (#R5H): the VFS has no persistent file handles. Linux on a
 * filesystem without export operations resolves the path and then fails
 * EOPNOTSUPP; unknown flags are EINVAL first. open_by_handle_at needs
 * CAP_DAC_READ_SEARCH, which no process holds: EPERM, as in a default
 * container.
 */
#define _GNU_SOURCE
#include <fcntl.h>
#include <sys/stat.h>
#include <errno.h>

#ifndef AT_HANDLE_FID
#define AT_HANDLE_FID 0x200
#endif
#ifndef AT_HANDLE_MNT_ID_UNIQUE
#define AT_HANDLE_MNT_ID_UNIQUE 0x001
#endif

int name_to_handle_at(int dirfd, const char *pathname, struct file_handle *handle, int *mount_id, int flags)
{
	struct stat st;
	if (flags & ~(AT_SYMLINK_FOLLOW | AT_EMPTY_PATH | AT_HANDLE_FID | AT_HANDLE_MNT_ID_UNIQUE)) {
		errno = EINVAL;
		return -1;
	}
	if (fstatat(dirfd, pathname, &st, (flags & AT_SYMLINK_FOLLOW ? 0 : AT_SYMLINK_NOFOLLOW) | (flags & AT_EMPTY_PATH)))
		return -1;
	errno = EOPNOTSUPP;
	return -1;
}

int open_by_handle_at(int mount_fd, struct file_handle *handle, int flags)
{
	errno = EPERM;
	return -1;
}
