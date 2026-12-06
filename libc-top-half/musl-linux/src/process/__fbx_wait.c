/*
 * firebox#20G: the linux family's do_wait over proc_join (see fbx_wait.h).
 *
 * proc_join carries Linux's whole wait: the join flags name the selector
 * (PROCESS_GROUP: the pid is a group, 0 the caller's) and the events
 * (WAKE_STOPPED, WAKE_CONTINUED, IGNORE_EXITED when WEXITED is absent) and
 * whether reporting consumes them (NO_REAP: WNOWAIT leaves the child exactly
 * as waitable as it was). The host's scan is Linux's wait_consider_task:
 * exits first, an exited child is no child of a wait without WEXITED, and
 * SA_NOCLDWAIT/SIG_IGN reap exits unreported. Before this, waitpid sent the
 * absolute value of a negative pid as a pid (waitpid(-pgid) waited for the
 * process numbered pgid), waitpid(0) asked for pid 0 (ECHILD), and waitid
 * refused WNOWAIT and WCONTINUED with EINVAL because the join always reaped
 * and never reported a continue.
 */
#include <errno.h>
#include <signal.h>
#include <wasi/api.h>
#include <wasi/libc.h>
#include "pthread_impl.h"
#include "fbx_wait.h"

pid_t __fbx_wait(idtype_t type, id_t id, int options, struct __fbx_wait_event *ev)
{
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
	/* firebox#HD5 — SA_RESTART: wait4 and waitid are on the signal(7)
	 * restart list. The handler has to run HERE, between the interrupted join
	 * and its restart, so the restart is this loop. firebox#XH1 — the join is
	 * bracketed in the inline-delivery window, so a handler that does not
	 * return (bash's trap longjmp) unwinds through guest frames only; see
	 * musl/src/process/waitpid.c, which owns both explanations. */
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
	if (code.tag == __WASI_JOIN_STATUS_TYPE_NOTHING && (options & WNOHANG))
		return 0;
	if (opid.tag != __WASI_OPTION_SOME) {
		/* Every report names its child; a host that says otherwise is not
		 * one this libc can read. */
		errno = EIO;
		return -1;
	}
	switch (code.tag) {
	case __WASI_JOIN_STATUS_TYPE_EXIT_NORMAL:
		ev->code = CLD_EXITED;
		ev->status = code.u.exit_normal & 0xff;
		break;
	case __WASI_JOIN_STATUS_TYPE_EXIT_SIGNAL:
		/* No process here dumps core, so a signal death is CLD_KILLED, as
		 * on Linux with RLIMIT_CORE 0. */
		ev->code = CLD_KILLED;
		ev->status = code.u.exit_signal.signal;
		break;
	case __WASI_JOIN_STATUS_TYPE_STOPPED:
		ev->code = CLD_STOPPED;
		ev->status = code.u.stopped;
		break;
	case __WASI_JOIN_STATUS_TYPE_CONTINUED:
		ev->code = CLD_CONTINUED;
		ev->status = SIGCONT;
		break;
	default:
		/* NOTHING without WNOHANG, or a tag this libc predates. */
		errno = EIO;
		return -1;
	}
	return opid.u.some;
}
