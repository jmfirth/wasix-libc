/*
 * firebox#B16 L5 (#R5H): preadv2/pwritev2. Flags 0 is preadv/pwritev (or
 * readv/writev at offset -1, the current position), as in musl. RWF_HIPRI is
 * a polling hint with no observable effect here, and RWF_DSYNC/RWF_SYNC make
 * the write durable with fdatasync/fsync after it, which is what they
 * promise. RWF_NOWAIT, RWF_APPEND and RWF_NOAPPEND need per-call host
 * behaviour the imports do not carry, and Linux reports a per-call flag the
 * file does not support, or an unknown one, as EOPNOTSUPP.
 */
#define _GNU_SOURCE
#include <sys/uio.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>

#define FBX_RWF_OK (RWF_HIPRI | RWF_DSYNC | RWF_SYNC)

static int check(int fd, int flags)
{
	if (fcntl(fd, F_GETFD) < 0) return -1;
	if (flags & ~FBX_RWF_OK) {
		errno = EOPNOTSUPP;
		return -1;
	}
	return 0;
}

ssize_t preadv2(int fd, const struct iovec *iov, int count, off_t ofs, int flags)
{
	if (check(fd, flags)) return -1;
	return ofs == -1 ? readv(fd, iov, count) : preadv(fd, iov, count, ofs);
}

ssize_t pwritev2(int fd, const struct iovec *iov, int count, off_t ofs, int flags)
{
	if (check(fd, flags)) return -1;
	ssize_t r = ofs == -1 ? writev(fd, iov, count) : pwritev(fd, iov, count, ofs);
	if (r >= 0 && (flags & (RWF_DSYNC | RWF_SYNC))) {
		if ((flags & RWF_SYNC ? fsync(fd) : fdatasync(fd)) < 0) return -1;
	}
	return r;
}
