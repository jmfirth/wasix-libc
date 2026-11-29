/*
 * firebox#B16 L5 (#R5H): swap is the host's; no process holds
 * CAP_SYS_ADMIN, so these fail EPERM as in a default container (swapon
 * rejects unknown flags first, EINVAL).
 */
#include <sys/swap.h>
#include <errno.h>

int swapon(const char *path, int flags)
{
	/* SWAP_FLAGS_VALID: PRIO_MASK|PREFER|DISCARD|DISCARD_ONCE|DISCARD_PAGES. */
	if (flags & ~0x7ffff) {
		errno = EINVAL;
		return -1;
	}
	errno = EPERM;
	return -1;
}

int swapoff(const char *path)
{
	errno = EPERM;
	return -1;
}
