/*
 * firebox#B16 L5 (#R5H): getdents (getdents64) and posix_getdents over the
 * fd_readdir import.
 *
 * Linux keeps a directory's read position in the open file description;
 * fd_readdir instead takes a cookie per call. The host keeps a seekable
 * position on a directory descriptor that dup shares, as Linux's does
 * (MEASURED: lseek on a directory fd stores and returns any offset, and a
 * dup sees it), so that position IS the cookie: each call reads from
 * lseek(fd, 0, SEEK_CUR), emits whole linux_dirent64 records, and leaves the
 * position at the last emitted record's d_off, the cookie of the entry after
 * it. lseek(fd, 0, SEEK_SET) rewinds, and a record's d_off is a valid seek
 * target, as on Linux.
 *
 * wasmer reports d_ino 0, so each entry is fstatat'd for its inode and type,
 * the same fallback readdir() takes; an entry that vanished in between is
 * skipped. A buffer too small for the first record is EINVAL.
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>
#include <errno.h>
#include <limits.h>
#include <sys/stat.h>
#include <wasi/api.h>
#include <wasi/libc.h>
#include "libc/dirent/dirent_impl.h"

static ssize_t fbx_getdents64(int fd, void *out, size_t len)
{
	off_t cookie = lseek(fd, 0, SEEK_CUR);
	if (cookie < 0) return -1;
	size_t cap = len < 4096 ? 4096 : len > 65536 ? 65536 : len;
	char *buf = malloc(cap);
	if (!buf) {
		errno = ENOMEM;
		return -1;
	}
	size_t used = 0, pos = 0, emitted = 0;
	__wasi_size_t got = 0;
	__wasi_errno_t err = __wasi_fd_readdir(fd, (uint8_t *)buf, cap, cookie, &got);
	if (err) {
		free(buf);
		errno = __wasilibc_errno_from_wasi(err);
		return -1;
	}
	used = got;
	off_t next = cookie;
	while (used - pos >= sizeof(__wasi_dirent_t)) {
		__wasi_dirent_t e;
		memcpy(&e, buf + pos, sizeof e);
		size_t esz = sizeof e + e.d_namlen;
		if (used - pos < esz) break; /* truncated by the host buffer */
		const char *name = buf + pos + sizeof e;
		pos += esz;
		if (e.d_namlen == 0 || e.d_namlen > NAME_MAX || memchr(name, 0, e.d_namlen)) {
			next = e.d_next;
			continue;
		}
		size_t rl = (offsetof(struct dirent, d_name) + e.d_namlen + 1 + 7) & ~(size_t)7;
		if (emitted + rl > len) {
			if (!emitted) {
				free(buf);
				errno = EINVAL;
				return -1;
			}
			break;
		}
		struct dirent *d = (struct dirent *)((char *)out + emitted);
		memcpy(d->d_name, name, e.d_namlen);
		d->d_name[e.d_namlen] = 0;
		unsigned long long ino = e.d_ino;
		unsigned char type = __wasilibc_filetype_to_dt(e.d_type);
		if (!ino) {
			struct stat st;
			if (fstatat(fd, d->d_name, &st, AT_SYMLINK_NOFOLLOW)) {
				if (errno == ENOENT) {
					next = e.d_next;
					continue;
				}
				free(buf);
				return -1;
			}
			ino = st.st_ino;
			type = __wasilibc_iftodt(st.st_mode & S_IFMT);
		}
		d->d_ino = ino;
		d->d_off = e.d_next;
		d->d_reclen = rl;
		d->d_type = type;
		emitted += rl;
		next = e.d_next;
	}
	free(buf);
	if (next != cookie && lseek(fd, next, SEEK_SET) < 0) return -1;
	return emitted;
}

int getdents(int fd, struct dirent *buf, size_t len)
{
	if (len > INT_MAX) len = INT_MAX;
	return fbx_getdents64(fd, buf, len);
}

ssize_t posix_getdents(int fd, void *buf, size_t len, int flags)
{
	/* musl 1.2.6: no flag is defined yet, and an unknown one is
	 * EOPNOTSUPP (MEASURED on Alpine). */
	if (flags) {
		errno = EOPNOTSUPP;
		return -1;
	}
	if (len > INT_MAX) len = INT_MAX;
	return fbx_getdents64(fd, buf, len);
}
