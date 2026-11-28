/*
 * firebox#B16 L5f: copy_file_range(2), as a copy through the provider.
 *
 * The host has no in-kernel copy, so the bytes pass through a buffer here
 * (pread/pwrite at the computed positions). What a caller can observe is the
 * kernel's: the argument checks in its order (fs/read_write.c:
 * copy_file_range, vfs_copy_file_range, generic_copy_file_checks), a copy
 * shortened at the source's EOF, the explicit offsets advanced and the file
 * positions left alone, or the reverse when an offset pointer is NULL.
 *
 * Not atomic against another thread moving the same file description, which
 * the kernel's is. libc++ <filesystem> copy_file and Rust std's io::copy use
 * it on a file they own.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

/* MAX_RW_COUNT at riscv's 4 KiB page: no single read or write moves more. */
#define FBX_MAX_RW_COUNT 0x7ffff000UL
#define FBX_COPY_CHUNK (128 * 1024)

ssize_t copy_file_range(int fd_in, off_t *off_in, int fd_out, off_t *off_out, size_t len, unsigned flags)
{
	struct stat si, so;
	if (fstat(fd_in, &si) || fstat(fd_out, &so)) {
		errno = EBADF;
		return -1;
	}

	off_t pos_in = off_in ? *off_in : lseek(fd_in, 0, SEEK_CUR);
	off_t pos_out = off_out ? *off_out : lseek(fd_out, 0, SEEK_CUR);
	if (flags) goto einval;

	if (S_ISDIR(si.st_mode) || S_ISDIR(so.st_mode)) {
		errno = EISDIR;
		return -1;
	}
	if (!S_ISREG(si.st_mode) || !S_ISREG(so.st_mode)) goto einval;

	int fl_in = fcntl(fd_in, F_GETFL), fl_out = fcntl(fd_out, F_GETFL);
	if (fl_in < 0 || fl_out < 0 || (fl_in & O_ACCMODE) == O_WRONLY
	    || (fl_out & O_ACCMODE) == O_RDONLY || (fl_out & O_APPEND)) {
		errno = EBADF;
		return -1;
	}

	if (len > FBX_MAX_RW_COUNT) len = FBX_MAX_RW_COUNT;
	if ((uint64_t)pos_in + len < (uint64_t)pos_in || (uint64_t)pos_out + len < (uint64_t)pos_out
	    || pos_in + (off_t)len < pos_in || pos_out + (off_t)len < pos_out) {
		errno = EOVERFLOW;
		return -1;
	}

	/* Shorten the copy to the source's EOF. */
	size_t count = pos_in >= si.st_size ? 0
		: ((uint64_t)(si.st_size - pos_in) < len ? (size_t)(si.st_size - pos_in) : len);

	/* No overlapped copy within one file. */
	if (si.st_dev == so.st_dev && si.st_ino == so.st_ino
	    && pos_out + (off_t)count > pos_in && pos_out < pos_in + (off_t)count)
		goto einval;
	if (pos_in < 0 || pos_out < 0) goto einval;
	if (!count) return 0;

	size_t bufsz = count < FBX_COPY_CHUNK ? count : FBX_COPY_CHUNK;
	char *buf = malloc(bufsz);
	if (!buf) {
		errno = ENOMEM;
		return -1;
	}

	size_t done = 0;
	int err = 0;
	while (done < count) {
		size_t want = count - done < bufsz ? count - done : bufsz;
		ssize_t r = pread(fd_in, buf, want, pos_in + (off_t)done);
		if (r < 0) { err = errno; break; }
		if (!r) break;
		size_t put = 0;
		while (put < (size_t)r) {
			ssize_t w = pwrite(fd_out, buf + put, (size_t)r - put, pos_out + (off_t)(done + put));
			if (w < 0) { err = errno; break; }
			put += (size_t)w;
		}
		done += put;
		if (err || put < (size_t)r) break;
	}
	free(buf);

	/* A partial copy reports what it moved, as the kernel's does. */
	if (!done && err) {
		errno = err;
		return -1;
	}
	if (off_in) *off_in = pos_in + (off_t)done;
	else lseek(fd_in, pos_in + (off_t)done, SEEK_SET);
	if (off_out) *off_out = pos_out + (off_t)done;
	else lseek(fd_out, pos_out + (off_t)done, SEEK_SET);
	return (ssize_t)done;

einval:
	errno = EINVAL;
	return -1;
}
