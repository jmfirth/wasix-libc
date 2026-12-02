#include <sys/stat.h>
#include <errno.h>
#include <wasi/libc.h>
#ifdef __wasilibc_unmodified_upstream
#include "syscall.h"

int mknodat(int fd, const char *path, mode_t mode, dev_t dev)
{
	return syscall(SYS_mknodat, fd, path, mode, dev);
}
#else
#include <string.h>
#include <wasi/api.h>
#include <common/fbx_wire.h> /* AT_FDCWD: census raw row at_fdcwd */
/* mknodat: route S_IFIFO to the WASIX runtime via __wasix_path_mknod
 * (firebox #28). Other node types (S_IFBLK, S_IFCHR, S_IFREG) are not
 * supported by the runtime; we surface that as ENOTSUP so callers can
 * branch instead of seeing a generic ENOSYS that suggests the syscall
 * is missing entirely.
 *
 * References:
 *   - jmfirth/wasmer firebox-patches: lib/wasix/src/syscalls/wasix/path_mknod.rs
 *   - wasi/api_wasix.h — __WASI_FILETYPE_FIFO + __wasix_path_mknod decl
 */
int mknodat(int fd, const char *path, mode_t mode, dev_t dev)
{
	if (!S_ISFIFO(mode)) {
		errno = ENOTSUP;
		return -1;
	}
#ifdef __linux__
	/* firebox#R4G: a NULL pathname is EFAULT, as in every *at() call
	 * (libc-bottom-half/sources/at_fdcwd.c), not address 0 read as "". */
	if (!path) {
		errno = EFAULT;
		return -1;
	}
#endif
	__wasi_errno_t err = __wasix_path_mknod(
		(__wasi_fd_t) __fbx_wire_dirfd_to(fd),
		path,
		strlen(path),
		(uint32_t)(mode & 07777),
		(uint64_t) dev
	);
	if (err != 0) {
		errno = __wasilibc_errno_from_wasi(err);
		return -1;
	}
	return 0;
}
#endif
