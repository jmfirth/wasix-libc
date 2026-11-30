/*
 * firebox#S7K: remap_file_pages(2), deprecated since Linux 3.16 (where the
 * kernel began emulating it with extra mappings). This substrate's mmap has
 * no nonlinear or partial-remap capability to emulate it with: ENOSYS, as on
 * a kernel built without it.
 */
#define _GNU_SOURCE
#include <sys/mman.h>
#include <errno.h>

int remap_file_pages(void *addr, size_t size, int prot, size_t pgoff, int flags)
{
	(void)addr;
	(void)size;
	(void)prot;
	(void)pgoff;
	(void)flags;
	errno = ENOSYS;
	return -1;
}
