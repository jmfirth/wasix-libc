#define _GNU_SOURCE
#include <sched.h>
#include <errno.h>
#include <unistd.h>

/* #QAF used CPU 0 when the guest had a single logical CPU. The host
 * reports its parallelism but has no import for the current CPU. */

int sched_getcpu(void)
{
	if (sysconf(_SC_NPROCESSORS_ONLN) == 1) return 0;
	errno = ENOSYS;
	return -1;
}
