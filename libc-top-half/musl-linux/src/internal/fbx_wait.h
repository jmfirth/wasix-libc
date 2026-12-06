/*
 * firebox#20G: the linux family's one wait, over proc_join.
 *
 * waitpid, wait4 and waitid are each Linux's do_wait with a different
 * selector, option set and result shape. __fbx_wait is that do_wait: it maps
 * the selector and the W* options onto proc_join's join flags, runs the join
 * inside the inline-delivery window with SA_RESTART restarts (firebox#XH1,
 * #HD5), and decodes the host's report into the (pid, si_code, si_status)
 * triple waitid fills. The callers validate their own options, as each Linux
 * syscall does, and only shape the result.
 */
#ifndef FBX_WAIT_H
#define FBX_WAIT_H

#include <features.h>
#include <sys/types.h>
#include <sys/wait.h>

struct __fbx_wait_event {
	int code;	/* CLD_EXITED, CLD_KILLED, CLD_STOPPED or CLD_CONTINUED */
	int status;	/* the exit status, or the signal */
};

/* type is P_ALL, P_PID or P_PGID (id 0: the caller's group); options holds
 * only WNOHANG, WNOWAIT, WEXITED, WSTOPPED and WCONTINUED. Returns the child's
 * pid with *ev filled, 0 when WNOHANG found nothing to report, or -1 with
 * errno set. */
hidden pid_t __fbx_wait(idtype_t type, id_t id, int options, struct __fbx_wait_event *ev);

#endif
