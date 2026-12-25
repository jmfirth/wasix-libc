#ifndef FBX_VFORK_PENDING_H
#define FBX_VFORK_PENDING_H

/* firebox#47K -- whose pending set a thread reads and writes.
 *
 * A vfork child is a new process with an empty pending set, but it runs in
 * its parent's memory, on the vforking thread. The pending set is libc
 * memory: the process's words (__wasm_pending_sigs), each thread's own
 * (struct pthread pending_sigs) and the siginfo records behind them. The
 * parent's other threads keep running through the window, and so does the
 * host on the parent's behalf: a sibling's kill(getpid()) is pending for the
 * PARENT, in the parent's words, and stays there.
 *
 * So those words are never the child's. While a thread is a vfork child its
 * whole pending set (it has one thread, so the process's set and the thread's
 * are one set) is a block of its own, which vfork() opens and closes with the
 * rest of its bracket (signal/sigaction.c, __fbx_sig_vfork_enter), and every
 * reader and writer of a pending word goes through the two accessors below.
 * Nothing is moved out of the parent's set and nothing is put back, so there
 * is no instant at which a sibling's signal can be overwritten, and no word
 * in which a sibling could find the child's.
 *
 * The host's half: it does not write a pending bit into guest memory for a
 * process inside a vfork window (wasmer state/env.rs, the three pend
 * primitives); the signal reaches __wasm_signal, which pends it here.
 */
#include <wasi/api.h>
#include "pthread_impl.h"

extern volatile int __wasm_pending_sigs[];

/* The calling thread's vfork-child pending words, or 0 outside a window. */
hidden volatile int *__fbx_vfork_pending_words(void);

/* Word `w` of the pending set of the calling thread's PROCESS. */
static inline volatile int *__fbx_process_pending(int w)
{
	volatile int *child = __fbx_vfork_pending_words();
	return child ? child + w : &__wasm_pending_sigs[w];
}

/* Word `w` of thread `t`'s own pending set. Another thread's is always its
 * struct pthread's: only the vforking thread itself is the child. */
static inline volatile int *__fbx_thread_pending(struct pthread *t, int w)
{
	if (t == __pthread_self()) {
		volatile int *child = __fbx_vfork_pending_words();
		if (child) return child + w;
	}
	return (volatile int *)&t->pending_sigs[w];
}

/* Which thread a libc signal call names inside a window: see sigaction.c. */
hidden __wasi_tid_t __fbx_self_delivery_tid(void);
hidden int __fbx_vfork_tkill_lender(int sig);
hidden void *__fbx_vfork_window_shut(void);

/* firebox#282: whose records of a signal (sigaction.c). A realtime signal sent
 * to a thread is that thread's; the process's may be taken by any thread. */
enum { FBX_SIGQ_PROCESS = 1, FBX_SIGQ_THREAD = 2, FBX_SIGQ_MINE = 3, FBX_SIGQ_ALL = 4 };
/* Queue a record for thread `to`, or with 0 for the process. */
hidden int __fbx_sigq_push(struct pthread *to, int sig, union sigval value, int code,
                           pid_t pid, uid_t uid, int timer);
/* Take the calling thread's oldest record of `sig`, else the process's, of those
 * `whose` names. Returns whose it was, or 0. */
hidden int __fbx_sigq_take(int sig, siginfo_t *si, int whose);
/* Are there records of realtime `sig` that `whose` names? */
hidden int __fbx_sigq_left(int sig, int whose);
/* `t` ends, or begins where another one was: what was sent to it is gone. */
hidden void __fbx_sigq_drop_thread(struct pthread *t) __attribute__((__weak__));
hidden void __fbx_vfork_window_open(void *window);
/* A process-directed signal for a process this vfork child borrows from. */
hidden int __fbx_vfork_notify_lender(pid_t registrant, int sig, union sigval value, int code);

/* abort.c's re-entry marker, which a vfork child's abort() leaves set. */
extern hidden volatile int __fbx_abort_final_tid;

#endif
