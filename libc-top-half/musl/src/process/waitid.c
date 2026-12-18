#include <unistd.h>
#ifdef __wasilibc_unmodified_upstream
#include <sys/wait.h>
#include "syscall.h"
#endif

#ifdef __wasilibc_unmodified_upstream
int waitid(idtype_t type, id_t id, siginfo_t *info, int options)
{
	return syscall_cp(SYS_waitid, type, id, info, options, 0);
}
#else
/*
 * firebox#HP0: waitid for the legacy family, over proc_join. The linux family
 * has its own (musl-linux/src/process/waitid.c over __fbx_wait, firebox#20G),
 * which replaces this file there; this is the same Linux do_wait, for the
 * family that had no waitid at all (a program calling it did not compile, and
 * Blink's SIGCHLD look-aside could not link).
 *
 * proc_join carries the whole wait: the join flags name the selector
 * (PROCESS_GROUP; id 0 is the caller's group) and the events (WAKE_STOPPED,
 * WAKE_CONTINUED, IGNORE_EXITED when WEXITED is absent) and whether the report
 * consumes them (NO_REAP: WNOWAIT leaves the child waitable). The siginfo_t is
 * Linux's: SIGCHLD, CLD_EXITED/KILLED/STOPPED/CONTINUED, si_status (the exit
 * status, or the signal), si_pid and si_uid; with WNOHANG and nothing to report
 * the call succeeds with the siginfo_t zeroed. A NULL info is allowed.
 *
 * P_PIDFD: there is no pidfd here, so no descriptor names a process: a
 * negative id is EINVAL and any other EBADF, what Linux answers for a
 * descriptor that is not a pidfd.
 */
#include <sys/wait.h>
#include <signal.h>
#include <string.h>
#include <errno.h>
#include <wasi/api.h>
#include <wasi/libc.h>
#include "pthread_impl.h"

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

	__wasi_join_flags_t flags = 0;
	if (options & WNOHANG) flags |= __WASI_JOIN_FLAGS_NON_BLOCKING;
	if (options & WSTOPPED) flags |= __WASI_JOIN_FLAGS_WAKE_STOPPED;
	if (options & WCONTINUED) flags |= __WASI_JOIN_FLAGS_WAKE_CONTINUED;
	if (!(options & WEXITED)) flags |= __WASI_JOIN_FLAGS_IGNORE_EXITED;
	if (options & WNOWAIT) flags |= __WASI_JOIN_FLAGS_NO_REAP;
	if (type == P_PGID) flags |= __WASI_JOIN_FLAGS_PROCESS_GROUP;

	__wasi_option_pid_t opid;
	__wasi_join_status_t code;
	int ret;
	/* SA_RESTART and the inline-delivery window, as waitpid.c explains
	 * (firebox#HD5, #XH1). */
	for (;;) {
		if (type == P_ALL) {
			opid.tag = __WASI_OPTION_NONE;
		} else {
			opid.tag = __WASI_OPTION_SOME;
			opid.u.some = id;
		}
		__wasm_inline_delivery_begin();
		ret = __wasi_proc_join(&opid, flags, &code);
		int restart = __wasm_inline_delivery_end_restart();
		if (ret == __WASI_ERRNO_INTR && restart)
			continue;
		break;
	}
	if (ret != 0) {
		errno = __wasilibc_errno_from_wasi(ret);
		return -1;
	}
	if (info) memset(info, 0, sizeof *info);
	if (code.tag == __WASI_JOIN_STATUS_TYPE_NOTHING && (options & WNOHANG))
		return 0;
	if (opid.tag != __WASI_OPTION_SOME) {
		/* Every report names its child. */
		errno = EIO;
		return -1;
	}
	int cld_code, cld_status;
	switch (code.tag) {
	case __WASI_JOIN_STATUS_TYPE_EXIT_NORMAL:
		cld_code = CLD_EXITED;
		cld_status = code.u.exit_normal & 0xff;
		break;
	case __WASI_JOIN_STATUS_TYPE_EXIT_SIGNAL:
		/* No process here dumps core: a signal death is CLD_KILLED, as on
		 * Linux with RLIMIT_CORE 0. */
		cld_code = CLD_KILLED;
		cld_status = code.u.exit_signal.signal;
		break;
	case __WASI_JOIN_STATUS_TYPE_STOPPED:
		cld_code = CLD_STOPPED;
		cld_status = code.u.stopped;
		break;
	case __WASI_JOIN_STATUS_TYPE_CONTINUED:
		cld_code = CLD_CONTINUED;
		cld_status = SIGCONT;
		break;
	default:
		errno = EIO;
		return -1;
	}
	if (info) {
		info->si_signo = SIGCHLD;
		info->si_code = cld_code;
		info->si_pid = opid.u.some;
		info->si_uid = getuid();
		info->si_status = cld_status;
	}
	return 0;
}
#endif
