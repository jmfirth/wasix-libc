#define _GNU_SOURCE
#include <sys/wait.h>
#include <sys/resource.h>
#include <string.h>
#include <errno.h>
#include "syscall.h"

pid_t wait4(pid_t pid, int *status, int options, struct rusage *ru)
{
	int r;
#ifdef __wasilibc_unmodified_upstream
#ifdef SYS_wait4_time64
	if (ru) {
		long long kru64[18];
		r = __syscall(SYS_wait4_time64, pid, status, options, kru64);
		if (!r) {
			ru->ru_utime = (struct timeval)
				{ .tv_sec = kru64[0], .tv_usec = kru64[1] };
			ru->ru_stime = (struct timeval)
				{ .tv_sec = kru64[2], .tv_usec = kru64[3] };
			char *slots = (char *)&ru->ru_maxrss;
			for (int i=0; i<14; i++)
				*(long *)(slots + i*sizeof(long)) = kru64[4+i];
		}
		if (SYS_wait4_time64 == SYS_wait4 || r != -ENOSYS)
			return __syscall_ret(r);
	}
#endif
	char *dest = ru ? (char *)&ru->ru_maxrss - 4*sizeof(long) : 0;
	r = __syscall(SYS_wait4, pid, status, options, dest);
	if (r>0 && ru && sizeof(time_t) > sizeof(long)) {
		long kru[4];
		memcpy(kru, dest, 4*sizeof(long));
		ru->ru_utime = (struct timeval)
			{ .tv_sec = kru[0], .tv_usec = kru[1] };
		ru->ru_stime = (struct timeval)
			{ .tv_sec = kru[2], .tv_usec = kru[3] };
	}
	return __syscall_ret(r);
#else
	/* firebox#B67: waitpid() reports its own failure through errno and
	 * returns -1, which __syscall_ret read as -EPERM: wait4 with no child
	 * failed EPERM where Linux says ECHILD (MEASURED against Alpine). The
	 * child's rusage is what the reap added to RUSAGE_CHILDREN, which is
	 * where Linux accounts a reaped child; ru_maxrss is the children's
	 * maximum after it, an upper bound on this child's. A wait that reaps
	 * nothing (WNOHANG with no change, a stop, a continue) leaves *ru zero,
	 * as Linux does for those. */
	struct rusage before, after;
	int st = 0;
	if (ru && getrusage(RUSAGE_CHILDREN, &before)) memset(&before, 0, sizeof before);
	r = waitpid(pid, &st, options);
	if (r < 0) return r;
	if (status) *status = st;
	if (ru) {
		memset(ru, 0, sizeof *ru);
		if (r > 0 && (WIFEXITED(st) || WIFSIGNALED(st)) && !getrusage(RUSAGE_CHILDREN, &after)) {
#define FBX_TV_SUB(a, b) ((struct timeval){ \
	.tv_sec = (a).tv_sec - (b).tv_sec - ((a).tv_usec < (b).tv_usec), \
	.tv_usec = (a).tv_usec - (b).tv_usec + ((a).tv_usec < (b).tv_usec ? 1000000 : 0) })
			ru->ru_utime = FBX_TV_SUB(after.ru_utime, before.ru_utime);
			ru->ru_stime = FBX_TV_SUB(after.ru_stime, before.ru_stime);
#undef FBX_TV_SUB
			ru->ru_maxrss = after.ru_maxrss;
			long *a = &after.ru_ixrss, *b = &before.ru_ixrss, *d = &ru->ru_ixrss;
			for (int i = 0; i < 13; i++) d[i] = a[i] - b[i];
		}
	}
	return r;
#endif
}
