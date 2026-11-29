/*
 * firebox#B16 L5 (#R5H): waitid over waitpid (the proc_join import).
 *
 * waitpid reports exits and, with WUNTRACED, stops: that covers WEXITED,
 * WSTOPPED and WNOHANG, for P_PID, P_PGID and P_ALL. The status is decoded
 * into the siginfo_t Linux fills (SIGCHLD, CLD_EXITED/KILLED/DUMPED/STOPPED,
 * si_status, si_pid, si_uid); with WNOHANG and nothing ready the call
 * succeeds with si_pid 0, as Linux zeroes it.
 *
 * Two requests have no join behind them: WNOWAIT (report a child but leave
 * it waitable) and WCONTINUED (the join reports no continue events), and
 * P_PIDFD names a descriptor kind this libc has no pidfd for. Satisfying any
 * of them through waitpid would reap a child the caller meant to leave, or
 * wait for an event that is never reported, so they fail EINVAL, the
 * waitid(2) errno for options or idtype it does not accept, as does a call
 * asking for no event at all.
 */
#define _GNU_SOURCE
#include <sys/wait.h>
#include <signal.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>

#ifndef P_PIDFD
#define P_PIDFD 3
#endif

int waitid(idtype_t type, id_t id, siginfo_t *info, int options)
{
	pid_t pid;
	int st = 0, wopt = 0;
	if (!(options & (WEXITED | WSTOPPED | WCONTINUED)) ||
	    (options & ~(WEXITED | WSTOPPED | WCONTINUED | WNOHANG | WNOWAIT | __WNOTHREAD | __WALL | __WCLONE))) {
		errno = EINVAL;
		return -1;
	}
	if (options & (WNOWAIT | WCONTINUED) || !(options & WEXITED)) {
		errno = EINVAL;
		return -1;
	}
	switch (type) {
	case P_ALL: pid = -1; break;
	case P_PID:
		if ((pid_t)id <= 0) {
			errno = EINVAL;
			return -1;
		}
		pid = id;
		break;
	case P_PGID:
		if ((pid_t)id < 0) {
			errno = EINVAL;
			return -1;
		}
		pid = id ? -(pid_t)id : 0;
		break;
	default:
		errno = EINVAL;
		return -1;
	}
	if (options & WNOHANG) wopt |= WNOHANG;
	if (options & WSTOPPED) wopt |= WUNTRACED;
	pid_t r = waitpid(pid, &st, wopt);
	if (r < 0) return -1;
	if (info) {
		memset(info, 0, sizeof *info);
		if (r == 0) return 0;
		info->si_signo = SIGCHLD;
		info->si_pid = r;
		info->si_uid = getuid();
		if (WIFEXITED(st)) {
			info->si_code = CLD_EXITED;
			info->si_status = WEXITSTATUS(st);
		} else if (WIFSIGNALED(st)) {
			info->si_code = WCOREDUMP(st) ? CLD_DUMPED : CLD_KILLED;
			info->si_status = WTERMSIG(st);
		} else if (WIFSTOPPED(st)) {
			info->si_code = CLD_STOPPED;
			info->si_status = WSTOPSIG(st);
		}
	}
	return 0;
}
