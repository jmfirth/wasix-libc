/*
 * firebox#20G: wait4 for the linux family, over waitpid. Replaces
 * musl/src/linux/wait4.c (the legacy family's, frozen), named in the
 * Makefile's FBX_L5_REPLACED; its rusage is that file's (firebox#B67).
 *
 * The child's rusage is what the reap added to RUSAGE_CHILDREN, which is
 * where Linux accounts a reaped child: the CPU times are the difference
 * across the wait, and ru_maxrss is 0 because the runtime does not account a
 * child's peak memory (getrusage.c). A stop or continue report reaps
 * nothing and leaves *ru zero. When nothing is reported (WNOHANG) *ru is not
 * written, as Linux copies it out only for a reported child.
 */
#define _GNU_SOURCE
#include <sys/wait.h>
#include <sys/resource.h>
#include <string.h>

pid_t wait4(pid_t pid, int *status, int options, struct rusage *ru)
{
	struct rusage before, after;
	int st = 0;
	if (ru && getrusage(RUSAGE_CHILDREN, &before)) memset(&before, 0, sizeof before);
	pid_t r = waitpid(pid, &st, options);
	if (r <= 0) return r;
	if (status) *status = st;
	if (ru) {
		memset(ru, 0, sizeof *ru);
		if ((WIFEXITED(st) || WIFSIGNALED(st)) && !getrusage(RUSAGE_CHILDREN, &after)) {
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
}
