/*
 * firebox#B16 L5 (#R5H): prlimit on the calling process (pid 0 or its own)
 * is getrlimit then setrlimit, with Linux's order: rlim_cur > rlim_max is
 * EINVAL before anything happens, and the old limit is written only when the
 * new one took. Another process's limits live in that process and the host
 * has no import to reach them: an existing pid is ENOSYS (class 4), a
 * missing one ESRCH.
 */
#define _GNU_SOURCE
#include <sys/resource.h>
#include <signal.h>
#include <unistd.h>
#include <errno.h>

int prlimit(pid_t pid, int resource, const struct rlimit *new_limit, struct rlimit *old_limit)
{
	struct rlimit tmp;
	if (pid && pid != getpid()) {
		if (kill(pid, 0) && errno == ESRCH) return -1;
		errno = ENOSYS;
		return -1;
	}
	if (new_limit && new_limit->rlim_cur > new_limit->rlim_max) {
		errno = EINVAL;
		return -1;
	}
	if (getrlimit(resource, &tmp)) return -1;
	if (new_limit && setrlimit(resource, new_limit)) return -1;
	if (old_limit) *old_limit = tmp;
	return 0;
}
