#include <stdlib.h>
#include <wasi/libc.h>
#ifdef __wasilibc_unmodified_upstream
#include <sys/wait.h>
#include "syscall.h"
#else
#include <sys/wait.h>
#include <unistd.h>
#include <wasi/api.h>
#include <errno.h>
#include "pthread_impl.h"
#endif
#ifdef __linux__
/* firebox#B16 L4b: musl has no W_EXITCODE/W_STOPCODE; this is the Linux wait
 * status encoding they name (exit code in bits 8-15, a stop as 0x7f), and the
 * WASIX-only EUNKNOWN is EIO per the census errno map. */
#define W_EXITCODE(ret, sig) ((ret) << 8 | (sig))
#define W_STOPCODE(sig) ((sig) << 8 | 0x7f)
#define EUNKNOWN EIO
#endif

pid_t waitpid(pid_t pid, int *status, int options)
{
#ifdef __wasilibc_unmodified_upstream
	return syscall_cp(SYS_wait4, pid, status, options, 0);
#else
	__wasi_join_flags_t flags = 0;
	if ((options & WNOHANG) != 0) {
		flags |= __WASI_JOIN_FLAGS_NON_BLOCKING;
	}
	if ((options & WUNTRACED) != 0) {
		flags |= __WASI_JOIN_FLAGS_WAKE_STOPPED;
	}
	/* firebox#HP0 — WCONTINUED was dropped, so waitpid(pid, &st, WCONTINUED)
	 * on a continued child blocked until the child ended (MEASURED, sigfid:
	 * the stopped-and-continued child was torn down rc 0 by the host's
	 * quiescence watchdog, and its SIGKILL found no process). The host has
	 * reported the edge since the linux family's waitpid asked for it. */
	if ((options & WCONTINUED) != 0) {
		flags |= __WASI_JOIN_FLAGS_WAKE_CONTINUED;
	}

	__wasi_option_pid_t opid;
	__wasi_join_status_t code;
	int ret, st;
	/* firebox#HD5 — SA_RESTART. wait4 is on the signal(7) restart list: a
	 * handler installed with SA_RESTART resumes the wait, the caller never sees
	 * EINTR. The host cannot restart it itself — the handler has to run HERE, in
	 * end() below, between the interrupted join and its restart — so the
	 * restart is this loop: re-issue the join when the handlers that just ran
	 * all carried SA_RESTART. MEASURED before: waitpid under an SA_RESTART
	 * handler returned -1/EINTR at 1.0s where Linux reaps the child at exit. */
	for (;;) {
	if (pid == -1) {
		opid.tag = __WASI_OPTION_NONE;
	} else {
		opid.tag = __WASI_OPTION_SOME;
		opid.u.some = abs(pid);
	}

	/* Firebox (#XH1): bracket the join in an INLINE-DELIVERY WINDOW.
	 *
	 * A blocking proc_join parks inside the host's block_on, where firebox#VHC
	 * fences guest dispatch by construction. firebox#XH1's PROC_JOIN_EINTR
	 * then resolves the join with EINTR and firebox#EE1's
	 * dispatch_fence_deferred_signals runs the handler in the syscall's own
	 * epilogue — a NESTED host invocation, made before this call has returned.
	 * bash's `trap … TERM` ends in sh_longjmp(wait_intr_buf), which must unwind
	 * PAST this frame; out of a nested invocation it would have to cross a host
	 * frame to do it, so pid 1's trap never ran even though #FWP had already
	 * fixed the routing that gets the signal here.
	 *
	 * With the window open, that nested __wasm_signal PENDS instead (the same
	 * outcome a blocked signal already gets), and end() dispatches it from HERE
	 * — ordinary guest code inside _start's own invocation, where the longjmp
	 * is an ordinary guest longjmp.
	 *
	 * end() is called on BOTH exits, before errno is read, because a join that
	 * completed normally can still have pended a signal inside the window. It
	 * may not return (that is the point), so nothing that must happen is
	 * sequenced after it. Other blocking wrappers that can return EINTR want
	 * the same bracket; adopting it site by site is owed, and the bracket is
	 * the shared mechanism that makes each adoption one line. */
	__wasm_inline_delivery_begin();
	ret = __wasi_proc_join((__wasi_option_pid_t*)&opid, flags, &code);
	int restart = __wasm_inline_delivery_end_restart();
	if (ret == __WASI_ERRNO_INTR && restart)
		continue;
	break;
	}
	if (ret != 0) {
		errno = __wasilibc_errno_from_wasi(ret);
		return -1;
	} else {
		// Firebox (#72N): POSIX `waitpid(-1, ..., WNOHANG)` on a
		// LIVE-but-not-ready child MUST return 0 (children exist, none
		// is reapable yet) — never ECHILD. The wasmer host any-child
		// NON_BLOCKING arm (proc_join.rs, #2JV) reports this as
		// `JoinStatusType::Nothing` and leaves the pid slot at
		// `OPTION_NONE` (only a reap/exit writes a pid). But the
		// `opid.tag != SOME -> ECHILD` check just below fires FIRST on
		// that `OPTION_NONE`, SHADOWING the `Nothing + WNOHANG -> 0`
		// branch further down (which #64 wrote for the specific-pid
		// case, where opid IS Some) — so the caller got ECHILD and
		// could not distinguish "children still running, keep waiting"
		// from "no children left, stop" (the #64 cmake/kwsys papercut
		// class: a poller abandons a still-running child).
		//
		// Hoist the any-child WNOHANG->0 return ABOVE the opid.tag
		// check. It is guarded on the ORIGINAL request `pid == -1`
		// (the any-child wait) so it fires ONLY for that case — the
		// host also emits `Nothing`+`OPTION_NONE` for a specific-pid
		// wait on a NON-child/absent pid (process is None), and POSIX
		// mandates ECHILD there, WNOHANG or not; that case has
		// `pid != -1`, so it correctly falls through to the ECHILD
		// branch. The specific-pid still-running case (`Nothing` with
		// opid == Some) is unchanged: it takes the `opid.tag == SOME`
		// path and hits #64's original `Nothing + WNOHANG -> 0` below.
		if (pid == -1 && code.tag == __WASI_JOIN_STATUS_TYPE_NOTHING &&
		    (options & WNOHANG) != 0) {
			if (status) {
				*status = 0;
			}
			return 0;
		}

		// Read the PID
		if (opid.tag == __WASI_OPTION_SOME) {
			pid = opid.u.some;
		} else {
			errno = ECHILD;
			return -1;
		}

		// Build the status code depending on what happened
		if (code.tag == __WASI_JOIN_STATUS_TYPE_NOTHING) {
			// Firebox (#64): POSIX `waitpid(pid, ..., WNOHANG)`
			// with a child that has NOT yet exited must return 0
			// (not `pid`). The wasmer host signals this state by
			// returning `JoinStatusType::Nothing` from `proc_join`
			// when the non-blocking try_join sees a still-running
			// child. Without this branch, any caller that treats
			// `result > 0` as "reaped" (e.g. cmake kwsys
			// ProcessUNIX.c `kwsysProcessDestroy`) incorrectly
			// marks a still-running child as terminated with
			// `WEXITSTATUS = 0`, which is the execute_process
			// `RESULT_VARIABLE` always-0 bug.
			if ((options & WNOHANG) != 0) {
				if (status) {
					*status = 0;
				}
				return 0;
			}
			st = 0;
		} else if (code.tag == __WASI_JOIN_STATUS_TYPE_EXIT_NORMAL) {
			st = W_EXITCODE(code.u.exit_normal, 0);
		} else if (code.tag == __WASI_JOIN_STATUS_TYPE_EXIT_SIGNAL) {
			st = W_EXITCODE(code.u.exit_signal.exit_code, code.u.exit_signal.signal);
		} else if (code.tag == __WASI_JOIN_STATUS_TYPE_STOPPED) {
			st = W_STOPCODE(code.u.stopped);
		} else if (code.tag == __WASI_JOIN_STATUS_TYPE_CONTINUED) {
			st = 0xffff; /* WIFCONTINUED */
		} else {
			errno = EUNKNOWN;
			return -1;
		}
		/* A NULL status is allowed (POSIX); it was written through. */
		if (status) *status = st;
		return pid;
	}
#endif
}
