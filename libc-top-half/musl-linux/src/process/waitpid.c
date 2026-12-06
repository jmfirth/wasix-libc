/*
 * firebox#20G: waitpid for the linux family, Linux's wait4 selector and
 * options over __fbx_wait. Replaces musl/src/process/waitpid.c (the legacy
 * family's, frozen), named in the Makefile's FBX_L5_REPLACED.
 *
 * pid < -1 waits for the group -pid, 0 for the caller's group, -1 for any
 * child, > 0 for that child. The options are wait4(2)'s: WNOHANG, WUNTRACED,
 * WCONTINUED and the three __W* modifiers; anything else (WNOWAIT included,
 * which only waitid takes) is EINVAL, where the legacy waitpid ignored it and
 * reaped. No process here is a clone child (one that signals its parent with
 * something other than SIGCHLD), so __WCLONE without __WALL selects nothing:
 * ECHILD, as Linux answers a __WCLONE wait for a fork child. __WNOTHREAD only
 * narrows which threads' children count, which every wait here already
 * honours for a single-threaded caller and widens otherwise (all threads of
 * a process share its children, as Linux's default).
 *
 * Nothing is written to *status unless a child is reported, as Linux leaves
 * it when WNOHANG finds nothing.
 */
#define _GNU_SOURCE
#include <sys/wait.h>
#include <errno.h>
#include <limits.h>
#include <signal.h>
#include "fbx_wait.h"

pid_t waitpid(pid_t pid, int *status, int options)
{
	if (options & ~(WNOHANG | WUNTRACED | WCONTINUED | __WNOTHREAD | __WCLONE | __WALL)) {
		errno = EINVAL;
		return -1;
	}
	if (pid == INT_MIN) {
		/* -INT_MIN names no group; Linux refuses it so. */
		errno = ESRCH;
		return -1;
	}
	if ((options & __WCLONE) && !(options & __WALL)) {
		errno = ECHILD;
		return -1;
	}
	idtype_t type;
	id_t id;
	if (pid < -1) {
		type = P_PGID;
		id = -pid;
	} else if (pid == -1) {
		type = P_ALL;
		id = 0;
	} else if (pid == 0) {
		type = P_PGID;
		id = 0;
	} else {
		type = P_PID;
		id = pid;
	}
	struct __fbx_wait_event ev;
	pid_t r = __fbx_wait(type, id, (options & (WNOHANG | WUNTRACED | WCONTINUED)) | WEXITED, &ev);
	if (r > 0 && status) {
		switch (ev.code) {
		case CLD_EXITED: *status = ev.status << 8; break;
		case CLD_KILLED: *status = ev.status; break;
		case CLD_DUMPED: *status = ev.status | 0x80; break;
		case CLD_STOPPED: *status = ev.status << 8 | 0x7f; break;
		case CLD_CONTINUED: *status = 0xffff; break;
		}
	}
	return r;
}
