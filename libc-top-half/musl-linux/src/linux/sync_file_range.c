/*
 * firebox#B16 L5 (#R5H): any write-out or wait flag is served by
 * fdatasync(), which writes and waits for the whole file: a superset of the
 * requested range, so the durability a caller asked for always holds. Flags
 * 0 is the no-op Linux defines. Argument and file-type checks are Linux's
 * (EINVAL for flags or a negative/overflowing range, ESPIPE for anything but
 * a regular file, directory, block device or symlink).
 */
#define _GNU_SOURCE
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <errno.h>
#include <stdint.h>

int sync_file_range(int fd, off_t pos, off_t len, unsigned flags)
{
	struct stat st;
	if (flags & ~(SYNC_FILE_RANGE_WAIT_BEFORE | SYNC_FILE_RANGE_WRITE | SYNC_FILE_RANGE_WAIT_AFTER)) {
		errno = EINVAL;
		return -1;
	}
	if (pos < 0 || len < 0 || (len && pos > INT64_MAX - len)) {
		errno = EINVAL;
		return -1;
	}
	if (fstat(fd, &st)) return -1;
	if (!S_ISREG(st.st_mode) && !S_ISDIR(st.st_mode) && !S_ISBLK(st.st_mode) && !S_ISLNK(st.st_mode)) {
		errno = ESPIPE;
		return -1;
	}
	if (!flags) return 0;
	return fdatasync(fd);
}
