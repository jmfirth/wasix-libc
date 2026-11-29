/*
 * firebox#B16 L5 (#R5H): readdir_r over this tree's readdir(). musl's copies
 * de->d_reclen bytes under the DIR's lock; the cloudlibc DIR has neither a
 * lock nor d_reclen set, so the entry is copied by field under one lock that
 * serialises readdir_r callers, and d_reclen is filled in as Linux's.
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <string.h>
#include <stddef.h>
#include <pthread.h>

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

int readdir_r(DIR *restrict dir, struct dirent *restrict buf, struct dirent **restrict result)
{
	int errno_save = errno, ret;
	struct dirent *de;
	pthread_mutex_lock(&lock);
	errno = 0;
	de = readdir(dir);
	if ((ret = errno)) {
		pthread_mutex_unlock(&lock);
		return ret;
	}
	errno = errno_save;
	if (de) {
		size_t n = strlen(de->d_name);
		buf->d_ino = de->d_ino;
		buf->d_off = de->d_off;
		buf->d_type = de->d_type;
		buf->d_reclen = (offsetof(struct dirent, d_name) + n + 1 + 7) & ~(size_t)7;
		memcpy(buf->d_name, de->d_name, n + 1);
	} else {
		buf = 0;
	}
	pthread_mutex_unlock(&lock);
	*result = buf;
	return 0;
}
