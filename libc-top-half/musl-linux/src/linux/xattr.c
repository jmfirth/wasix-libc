/*
 * firebox#B16 L5 (#R5H): extended attributes on a filesystem that has none.
 *
 * Firebox's VFS stores no extended attributes and the host has no xattr
 * import, so every file is on a filesystem without xattr support. Linux
 * answers that case without a special errno of its own: the lookup runs, and
 * then the attribute operation finds no handler for any namespace and fails
 * EOPNOTSUPP (== ENOTSUP). Listing finds nothing, so listxattr returns 0, the
 * true length of an empty list. These functions reproduce exactly that, in the
 * kernel's order (flags and name, then the object, then the VFS permission
 * check, then the handler), so a program sees what it would see on a Linux
 * filesystem mounted without xattr support. Nothing is ever claimed to be
 * stored.
 *
 * The permission check (xattr_permission) answers before any filesystem
 * does: user.* exists only on regular files and directories, so on anything
 * else a write is EPERM and a read ENODATA (MEASURED on both references,
 * lsetxattr/lgetxattr on a symlink); trusted.* needs CAP_SYS_ADMIN, which no
 * Firebox process holds, with the same two answers.
 *
 * A host xattr store would turn these into real implementations (class 4 work,
 * not this file's).
 */
#include <sys/xattr.h>
#include <sys/stat.h>
#include <errno.h>
#include <string.h>

/* XATTR_NAME_MAX / XATTR_SIZE_MAX from linux/limits.h (the uapi tree is
 * installed with these headers, but libc's own TUs do not depend on it). */
#define FBX_XATTR_NAME_MAX 255
#define FBX_XATTR_SIZE_MAX 65536

enum { BY_PATH, BY_LPATH, BY_FD };

/* import_xattr_name(): an empty or overlong name is ERANGE. */
static int name_ok(const char *name)
{
	size_t n = strnlen(name, FBX_XATTR_NAME_MAX + 1);
	if (n == 0 || n > FBX_XATTR_NAME_MAX) {
		errno = ERANGE;
		return 0;
	}
	return 1;
}

/* The object must exist: stat/lstat/fstat give the lookup's own errno
 * (ENOENT, ENOTDIR, ELOOP, EACCES, EBADF). */
static int object_ok(int how, const char *path, int fd, mode_t *mode)
{
	struct stat st;
	int r = how == BY_FD ? fstat(fd, &st) : how == BY_LPATH ? lstat(path, &st) : stat(path, &st);
	if (r) return 0;
	*mode = st.st_mode;
	return 1;
}

/* After the lookup: the permission check, then a filesystem with no
 * handler for any namespace. Always fails. */
static int refuse(const char *name, mode_t mode, int write)
{
	if ((!strncmp(name, "user.", 5) && !S_ISREG(mode) && !S_ISDIR(mode)) ||
	    !strncmp(name, "trusted.", 8))
		errno = write ? EPERM : ENODATA;
	else
		errno = EOPNOTSUPP;
	return -1;
}

static ssize_t get_rm(int how, const char *path, int fd, const char *name, int write)
{
	mode_t mode;
	if (how == BY_FD) {
		if (!object_ok(how, path, fd, &mode)) return -1;
		if (!name_ok(name)) return -1;
	} else {
		if (!name_ok(name)) return -1;
		if (!object_ok(how, path, fd, &mode)) return -1;
	}
	return refuse(name, mode, write);
}

static ssize_t get(int how, const char *path, int fd, const char *name)
{
	return get_rm(how, path, fd, name, 0);
}

static ssize_t list(int how, const char *path, int fd)
{
	mode_t mode;
	if (!object_ok(how, path, fd, &mode)) return -1;
	return 0;
}

static int set(int how, const char *path, int fd, const char *name, size_t size, int flags)
{
	mode_t mode;
	if (how == BY_FD && !object_ok(how, path, fd, &mode)) return -1;
	if (flags & ~(XATTR_CREATE | XATTR_REPLACE)) {
		errno = EINVAL;
		return -1;
	}
	if (!name_ok(name)) return -1;
	if (size > FBX_XATTR_SIZE_MAX) {
		errno = E2BIG;
		return -1;
	}
	if (how != BY_FD && !object_ok(how, path, fd, &mode)) return -1;
	return refuse(name, mode, 1);
}

static int rm(int how, const char *path, int fd, const char *name)
{
	return get_rm(how, path, fd, name, 1);
}

ssize_t getxattr(const char *path, const char *name, void *value, size_t size)
{
	return get(BY_PATH, path, -1, name);
}

ssize_t lgetxattr(const char *path, const char *name, void *value, size_t size)
{
	return get(BY_LPATH, path, -1, name);
}

ssize_t fgetxattr(int fd, const char *name, void *value, size_t size)
{
	return get(BY_FD, 0, fd, name);
}

ssize_t listxattr(const char *path, char *list_, size_t size)
{
	return list(BY_PATH, path, -1);
}

ssize_t llistxattr(const char *path, char *list_, size_t size)
{
	return list(BY_LPATH, path, -1);
}

ssize_t flistxattr(int fd, char *list_, size_t size)
{
	return list(BY_FD, 0, fd);
}

int setxattr(const char *path, const char *name, const void *value, size_t size, int flags)
{
	return set(BY_PATH, path, -1, name, size, flags);
}

int lsetxattr(const char *path, const char *name, const void *value, size_t size, int flags)
{
	return set(BY_LPATH, path, -1, name, size, flags);
}

int fsetxattr(int fd, const char *name, const void *value, size_t size, int flags)
{
	return set(BY_FD, 0, fd, name, size, flags);
}

int removexattr(const char *path, const char *name)
{
	return rm(BY_PATH, path, -1, name);
}

int lremovexattr(const char *path, const char *name)
{
	return rm(BY_LPATH, path, -1, name);
}

int fremovexattr(int fd, const char *name)
{
	return rm(BY_FD, 0, fd, name);
}
