/*
 * firebox#B16 L5 (#R5H): splice and vmsplice over the read/write imports.
 *
 * Linux moves pipe buffers by reference; here the bytes are copied through
 * libc memory. The copy is invisible to the caller: the same bytes leave the
 * source and arrive at the destination, offsets advance the same way, and
 * the argument checks are Linux's (EBADF for a descriptor not open in the
 * needed direction, EINVAL unless exactly the splice shapes Linux accepts,
 * ESPIPE for an offset on a pipe or an offset on a descriptor that cannot
 * pwrite/pread). One call moves at most one chunk, as splice may.
 *
 * The one hazard of copying is bytes read but not yet written. They are
 * never dropped while the destination can still accept them: a destination
 * that would block is waited on (poll) until the chunk is out. Under
 * SPLICE_F_NONBLOCK the pipe end is polled before anything is read, and a
 * pipe destination's chunk is capped at PIPE_BUF, which a writable pipe
 * accepts whole. Bytes are lost only if the destination fails outright
 * mid-chunk (EPIPE, ENOSPC), where Linux would have left them in the source
 * pipe; the count already written is returned.
 */
#define _GNU_SOURCE
#include <fcntl.h>
#include <unistd.h>
#include <poll.h>
#include <limits.h>
#include <sys/stat.h>
#include <sys/uio.h>
#include <errno.h>
#include <stdlib.h>

#define SPLICE_F_ALL (SPLICE_F_MOVE | SPLICE_F_NONBLOCK | SPLICE_F_MORE | SPLICE_F_GIFT)
#define CHUNK 65536

static int is_pipe(int fd, int *ispipe, int *fl)
{
	struct stat st;
	if ((*fl = fcntl(fd, F_GETFL)) < 0 || fstat(fd, &st)) return -1;
	*ispipe = S_ISFIFO(st.st_mode);
	return 0;
}

static int wait_for(int fd, short ev)
{
	struct pollfd p = { .fd = fd, .events = ev };
	int r;
	do r = poll(&p, 1, -1); while (r < 0 && errno == EINTR);
	return r < 0 ? -1 : 0;
}

static int ready_now(int fd, short ev)
{
	struct pollfd p = { .fd = fd, .events = ev };
	return poll(&p, 1, 0) > 0;
}

ssize_t splice(int in, off_t *off_in, int out, off_t *off_out, size_t len, unsigned flags)
{
	int pin, pout, flin, flout;
	if (is_pipe(in, &pin, &flin) || is_pipe(out, &pout, &flout)) return -1;
	if ((flin & O_ACCMODE) == O_WRONLY || (flout & O_ACCMODE) == O_RDONLY) {
		errno = EBADF;
		return -1;
	}
	if (flags & ~SPLICE_F_ALL || (!pin && !pout) || (flout & O_APPEND)) {
		errno = EINVAL;
		return -1;
	}
	if ((pin && off_in) || (pout && off_out)) {
		errno = ESPIPE;
		return -1;
	}
	if ((off_in && *off_in < 0) || (off_out && *off_out < 0)) {
		errno = EINVAL;
		return -1;
	}
	if (pin && pout) {
		struct stat a, b;
		if (!fstat(in, &a) && !fstat(out, &b) && a.st_dev == b.st_dev && a.st_ino == b.st_ino) {
			errno = EINVAL;
			return -1;
		}
	}
	if (!len) return 0;

	int nonblock = flags & SPLICE_F_NONBLOCK;
	if (nonblock && ((pin && !ready_now(in, POLLIN)) || (pout && !ready_now(out, POLLOUT)))) {
		errno = EAGAIN;
		return -1;
	}
	size_t want = len < CHUNK ? len : CHUNK;
	if (pout && (nonblock || (flout & O_NONBLOCK)) && want > PIPE_BUF) want = PIPE_BUF;

	char *buf = malloc(want);
	if (!buf) {
		errno = ENOMEM;
		return -1;
	}
	ssize_t n = off_in ? pread(in, buf, want, *off_in) : read(in, buf, want);
	if (n <= 0) {
		free(buf);
		return n;
	}
	if (off_in) *off_in += n;

	ssize_t done = 0;
	while (done < n) {
		ssize_t w = off_out ? pwrite(out, buf + done, n - done, *off_out + done)
		                    : write(out, buf + done, n - done);
		if (w < 0) {
			if ((errno == EAGAIN || errno == EINTR) && !wait_for(out, POLLOUT)) continue;
			if (done) break;
			free(buf);
			return -1;
		}
		done += w;
	}
	free(buf);
	if (off_out) *off_out += done;
	return done;
}

ssize_t vmsplice(int fd, const struct iovec *iov, size_t cnt, unsigned flags)
{
	int p, fl;
	if (flags & ~SPLICE_F_ALL || cnt > IOV_MAX) {
		errno = EINVAL;
		return -1;
	}
	if (is_pipe(fd, &p, &fl)) return -1;
	if (!p) {
		errno = EBADF;
		return -1;
	}
	if (!cnt) return 0;
	int wr = (fl & O_ACCMODE) != O_RDONLY;
	if ((flags & SPLICE_F_NONBLOCK) && !ready_now(fd, wr ? POLLOUT : POLLIN)) {
		errno = EAGAIN;
		return -1;
	}
	return wr ? writev(fd, iov, cnt) : readv(fd, iov, cnt);
}
