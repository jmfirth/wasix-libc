/*
 * firebox#B16 L5f: statx(2), from the stat the substrate has.
 *
 * The host has no statx; this is musl 1.2.6's own fallback for a kernel
 * without one (src/stat/statx.c), with the kernel's argument checks in front
 * of it, because here it is the only implementation and the checks are what
 * a program probes. Rust std's try_statx asks statx(0, NULL, 0, mask, NULL)
 * for EFAULT to decide that statx exists.
 *
 * The result claims STATX_BASIC_STATS, the fields a struct stat carries. The
 * host keeps no birth time and no mount id, so STATX_BTIME and STATX_MNT_ID
 * stay clear (a caller that asked for them sees they were not filled), and
 * the attribute words are 0.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>

/* <linux/stat.h>'s STATX__RESERVED; the musl header does not repeat it. */
#define FBX_STATX__RESERVED 0x80000000U

int statx(int dirfd, const char *restrict path, int flags, unsigned mask, struct statx *restrict stx)
{
	struct stat st;
	int r;

	/* fs/stat.c: do_statx, then vfs_statx. */
	if (mask & FBX_STATX__RESERVED) goto einval;
	if ((flags & AT_STATX_SYNC_TYPE) == AT_STATX_SYNC_TYPE) goto einval;
	if (flags & ~(AT_SYMLINK_NOFOLLOW | AT_NO_AUTOMOUNT | AT_EMPTY_PATH | AT_STATX_SYNC_TYPE))
		goto einval;

	if ((flags & AT_EMPTY_PATH) && (!path || !*path)) {
		/* The descriptor itself; AT_FDCWD names the working directory. */
		r = dirfd == AT_FDCWD ? fstatat(AT_FDCWD, ".", &st, 0) : fstat(dirfd, &st);
	} else if (!path) {
		errno = EFAULT;
		return -1;
	} else if (!*path) {
		errno = ENOENT;
		return -1;
	} else {
		/* AT_NO_AUTOMOUNT has no effect: there is no automounter. The
		 * sync type only says how fresh a network fs's answer must be. */
		r = fstatat(dirfd, path, &st, flags & AT_SYMLINK_NOFOLLOW);
	}
	if (r) return r;
	if (!stx) {
		errno = EFAULT;
		return -1;
	}

	*stx = (struct statx){
		.stx_mask = STATX_BASIC_STATS,
		.stx_blksize = st.st_blksize,
		.stx_nlink = st.st_nlink,
		.stx_uid = st.st_uid,
		.stx_gid = st.st_gid,
		.stx_mode = st.st_mode,
		.stx_ino = st.st_ino,
		.stx_size = st.st_size,
		.stx_blocks = st.st_blocks,
		.stx_atime.tv_sec = st.st_atim.tv_sec,
		.stx_atime.tv_nsec = st.st_atim.tv_nsec,
		.stx_mtime.tv_sec = st.st_mtim.tv_sec,
		.stx_mtime.tv_nsec = st.st_mtim.tv_nsec,
		.stx_ctime.tv_sec = st.st_ctim.tv_sec,
		.stx_ctime.tv_nsec = st.st_ctim.tv_nsec,
		.stx_rdev_major = major(st.st_rdev),
		.stx_rdev_minor = minor(st.st_rdev),
		.stx_dev_major = major(st.st_dev),
		.stx_dev_minor = minor(st.st_dev),
	};
	return 0;

einval:
	errno = EINVAL;
	return -1;
}
