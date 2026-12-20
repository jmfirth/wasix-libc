#include <stdlib.h>
#include <signal.h>
#ifdef __wasilibc_unmodified_upstream
#include "syscall.h"
#else
#include <wasi/api.h>
#endif
#include "pthread_impl.h"
#include "fbx_vfork_pending.h"
#include "atomic.h"
#include "lock.h"
#include "ksigaction.h"

/* firebox#R3M — declare to the host that THIS process is dying of SIGABRT's
 * default action, so the `_Exit(127)` below is read as a signal death and not
 * as a program that happened to exit 127. First-wins (see sigaction.c), so an
 * outer terminate_handler(SIGTERM) that called us keeps its own attribution and
 * is not relabelled SIGABRT.
 *
 * WHY HERE AND NOT ONLY IN core_handler. MEASURED 2026-08-08: when abort() is
 * called from inside a user signal handler, the raise(SIGABRT) below never
 * delivers — the host refuses a nested __wasm_signal dispatch (firebox#912) —
 * so core_handler is never entered and every SIGABRT-in-a-handler termination
 * would go unattributed. This is the one place every abort() path passes
 * through. */
__attribute__((__visibility__("hidden")))
void __fbx_note_terminating(int sig);

#ifndef __wasilibc_unmodified_upstream
/* Defined in signal/sigaction.c; pthread_impl.h declares it upstream-only. */
int __libc_sigaction(int, const struct sigaction *, struct sigaction *);

/* firebox#DW1 — tid of the thread whose abort() is inside its FINAL raise, or
 * 0. See the re-raise below for why a re-entry must not reach LOCK again.
 *
 * firebox#47K — a vfork child's abort() writes the tid of the thread it
 * borrowed, the PARENT's, and then dies. The vfork bracket (sigaction.c)
 * puts the parent's value back, or the parent's own later abort() on that
 * thread would take the re-entry exit below and report a plain exit 127. */
hidden volatile int __fbx_abort_final_tid;
#endif

_Noreturn void abort(void)
{
#ifndef __wasilibc_unmodified_upstream
	/* firebox#DW1 — re-entered from our own final raise: the default action
	 * was dispatched in-guest (core_handler -> abort) because the host could
	 * not read the disposition. We already hold __abort_lock, so taking it
	 * again would self-deadlock. We are inside the SIGABRT dispatch, so this
	 * _Exit(127) is attributed SIGABRT by the host (__fbx_terminating_sig was
	 * declared by the outermost abort()). */
	if (__fbx_abort_final_tid && __fbx_abort_final_tid == __pthread_self()->tid)
		_Exit(127);
#endif
	__fbx_note_terminating(SIGABRT);
	raise(SIGABRT);

	/* If there was a SIGABRT handler installed and it returned, or if
	 * SIGABRT was blocked or ignored, take an AS-safe lock to prevent
	 * sigaction from installing a new SIGABRT handler, uninstall any
	 * handler that may be present, and re-raise the signal to generate
	 * the default action of abnormal termination. */
	__block_all_sigs(0);
	LOCK(__abort_lock);
#ifdef __wasilibc_unmodified_upstream
	__syscall(SYS_rt_sigaction, SIGABRT,
		&(struct k_sigaction){.handler = SIG_DFL}, 0, _NSIG/8);
	__syscall(SYS_tkill, __pthread_self()->tid, SIGABRT);
	__syscall(SYS_rt_sigprocmask, SIG_UNBLOCK,
		&(long[_NSIG/(8*sizeof(long))]){1UL<<(SIGABRT-1)}, 0, _NSIG/8);
#else
	/* firebox#DW1 — the upstream sequence above, on the wasix primitives.
	 * This branch used to re-raise with SIGABRT still BLOCKED (by the
	 * __block_all_sigs just above) and its handler still installed, so the
	 * re-raise could only pend and the process fell through to a plain
	 * _Exit(127): a SIGABRT handler that returned, SIGABRT blocked by the
	 * caller, all reported WIFEXITED(127)
	 * where Linux — and POSIX ("abort() shall override blocking or ignoring
	 * the SIGABRT signal") — report WIFSIGNALED/SIGABRT. MEASURED 2026-09-26
	 * on main AND worker threads alike.
	 *
	 * Reset the disposition to SIG_DFL (__libc_sigaction, not sigaction: the
	 * latter takes __abort_lock, which we hold), unblock SIGABRT alone on THIS
	 * thread's mask (firebox#35F: the mask is per-thread), and re-raise. The
	 * host now reads "no handler" off __fbx_handler_set and applies SIGABRT's
	 * default action, killing the whole process with WTERMSIG=6. Where it
	 * cannot read the disposition the raise dispatches core_handler in-guest,
	 * which re-enters abort() — the guard at the top turns that into the
	 * attributed in-dispatch _Exit(127).
	 *
	 * firebox#MG7 — and then the upstream tail below, as on Linux. Surviving
	 * the final raise means the signal was suppressed: the namespace init
	 * ignores a kill()-sent SIG_DFL signal (SIGNAL_UNKILLABLE), so on Linux
	 * abort() at pid 1 dies by a_crash()'s forced SIGSEGV, status 139
	 * (MEASURED, Alpine abbc135a7d39, every variant: plain, SIGABRT handler
	 * that returns, blocked, ignored, called from a handler). This branch
	 * used to _Exit(127) here instead, which at pid 1 reported a plain exit
	 * 127 where Linux reports a SIGSEGV death. */
	__libc_sigaction(SIGABRT, &(struct sigaction){.sa_handler = SIG_DFL}, 0);
	{
		struct pthread *self = __pthread_self();
		self->blocked_sigmask[(SIGABRT-1)/(8*sizeof(long))] &=
			~(1UL << ((SIGABRT-1) % (8*sizeof(long))));
		__fbx_abort_final_tid = self->tid;
		/* firebox#47K -- a vfork child's is the parent thread's, as the
		 * raise() above was (sigaction.c, __fbx_vfork_tkill_lender). */
		if (!__fbx_vfork_tkill_lender(SIGABRT))
			(void)__wasi_thread_signal(self->tid, SIGABRT);
	}
#endif

	/* Beyond this point should be unreachable. */
	a_crash();
	raise(SIGKILL);
	_Exit(127);
}
