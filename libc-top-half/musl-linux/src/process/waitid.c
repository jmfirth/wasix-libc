/*
 * firebox#B16 L5 (#R5H), firebox#20G: waitid over __fbx_wait (proc_join).
 *
 * Every option Linux takes: WEXITED, WSTOPPED, WCONTINUED, WNOHANG, WNOWAIT
 * and the three __W* modifiers (as waitpid.c reads them), for P_ALL, P_PID
 * and P_PGID (id 0: the caller's group, as Linux since 5.4). The siginfo_t is
 * Linux's: SIGCHLD, CLD_EXITED/KILLED/STOPPED/CONTINUED, si_status, si_pid,
 * si_uid; with WNOHANG and nothing to report the call succeeds with the
 * whole siginfo_t zeroed, as Linux writes it. A NULL info is allowed.
 *
 * WNOWAIT reports and leaves the child waitable (the host's NO_REAP join):
 * the next wait reports the same child again. Rust's shared_child, under
 * duct, waits with WEXITED|WNOWAIT so a concurrent kill() cannot reach a
 * recycled pid; with WNOWAIT refused (the #R5H shape), every such wait
 * failed EINVAL.
 *
 * P_PIDFD: this libc has no pidfd (pidfd_open is ENOSYS), so no descriptor
 * names a process. A negative id is EINVAL and any other is EBADF, which is
 * exactly what Linux answers for a descriptor that is not a pidfd.
 */
#define _GNU_SOURCE
#include <sys/wait.h>
#include <signal.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include "fbx_wait.h"

#ifndef P_PIDFD
#define P_PIDFD 3
#endif

int waitid(idtype_t type, id_t id, siginfo_t *info, int options)
{
	if (!(options & (WEXITED | WSTOPPED | WCONTINUED)) ||
	    (options & ~(WEXITED | WSTOPPED | WCONTINUED | WNOHANG | WNOWAIT | __WNOTHREAD | __WALL | __WCLONE))) {
		errno = EINVAL;
		return -1;
	}
	switch (type) {
	case P_ALL:
		break;
	case P_PID:
		if ((pid_t)id <= 0) {
			errno = EINVAL;
			return -1;
		}
		break;
	case P_PGID:
		if ((pid_t)id < 0) {
			errno = EINVAL;
			return -1;
		}
		break;
	case P_PIDFD:
		errno = (int)id < 0 ? EINVAL : EBADF;
		return -1;
	default:
		errno = EINVAL;
		return -1;
	}
	if ((options & __WCLONE) && !(options & __WALL)) {
		errno = ECHILD;
		return -1;
	}
	struct __fbx_wait_event ev;
	pid_t r = __fbx_wait(type, id, options & (WEXITED | WSTOPPED | WCONTINUED | WNOHANG | WNOWAIT), &ev);
	if (r < 0) return -1;
	if (info) {
		memset(info, 0, sizeof *info);
		if (r > 0) {
			info->si_signo = SIGCHLD;
			info->si_code = ev.code;
			info->si_pid = r;
			info->si_uid = getuid();
			info->si_status = ev.status;
		}
	}
	return 0;
}
