/*
 * firebox#B16 L5 (#R5H): tee duplicates a pipe's contents without consuming
 * them, which needs a host pipe peek the host does not have (class 4; splice
 * and vmsplice do not need one and are implemented). ENOSYS until then.
 */
#define _GNU_SOURCE
#include <fcntl.h>
#include <errno.h>

ssize_t tee(int src, int dest, size_t len, unsigned flags)
{
	errno = ENOSYS;
	return -1;
}
