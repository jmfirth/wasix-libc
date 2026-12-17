#define _GNU_SOURCE
#include <sched.h>
#include <errno.h>
#include <string.h>
#include <unistd.h>
#include "pthread_impl.h"
#include "sched_impl.h"

/* #QAF's original one-CPU mask predates thread_parallelism. The host
 * schedules each thread across all CPUs exposed to this guest. Use the
 * same count as sysconf so affinity consumers (e.g. Linux libuv) see the
 * whole set. Neither API can pin a thread to a proper subset. */
static int get_mask(size_t size, cpu_set_t *set)
{
	long n = sysconf(_SC_NPROCESSORS_ONLN);
	if (size % sizeof(long) || size < CPU_ALLOC_SIZE(n))
		return EINVAL;
	memset(set, 0, size);
	for (long i = 0; i < n; i++)
		CPU_SET_S(i, size, set);
	return 0;
}

static int set_mask(size_t size, const cpu_set_t *set)
{
	/* Linux intersects the requested mask with the online CPUs. A short
	 * mask is zero-extended, and bits past the last CPU are ignored. */
	const unsigned char *bits = (const unsigned char *)set;
	long n = sysconf(_SC_NPROCESSORS_ONLN);
	long count = 0;
	for (long i = 0; i < n && (size_t)i/8 < size; i++)
		if (bits[i/8] & (1U << (i%8))) count++;
	if (!count) return EINVAL;
	return count == n ? 0 : ENOTSUP;
}

int sched_getaffinity(pid_t pid, size_t size, cpu_set_t *set)
{
	if (!set || !size) {
		errno = EINVAL;
		return -1;
	}
	if (__sched_pid_check(pid) != 0)
		return -1;
	int e = get_mask(size, set);
	if (e) errno = e;
	return e ? -1 : 0;
}

int sched_setaffinity(pid_t pid, size_t size, const cpu_set_t *set)
{
	if (!set || !size) {
		errno = EINVAL;
		return -1;
	}
	if (__sched_pid_check_write(pid) != 0)
		return -1;
	int e = set_mask(size, set);
	if (e) errno = e;
	return e ? -1 : 0;
}

/* The _np variants return an errno value directly. A cleared tid means
 * the thread has exited. */
int pthread_getaffinity_np(pthread_t td, size_t size, cpu_set_t *set)
{
	if (!set || !size)
		return EINVAL;
	if (!td->tid)
		return ESRCH;
	return get_mask(size, set);
}

int pthread_setaffinity_np(pthread_t td, size_t size, const cpu_set_t *set)
{
	if (!set || !size)
		return EINVAL;
	if (!td->tid)
		return ESRCH;
	return set_mask(size, set);
}
