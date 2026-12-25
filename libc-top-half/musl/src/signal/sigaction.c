#include <signal.h>
#include <errno.h>
#include <stdint.h>
#include <stddef.h>  /* firebox#KKR — offsetof() for __fbx_blocked_off */
#include <string.h>
#include <unistd.h>  /* firebox#VYD — getpid()/getuid() for the self-raise ring record */
#include <sysexits.h>
#ifndef __wasilibc_unmodified_upstream
#include <wasi/api.h>
#include <wasi/api_firebox.h>  /* firebox#1QR — __wasix_proc_get_sigmask */
#endif
#include "syscall.h"
#include "pthread_impl.h"
#include "libc.h"
#include "lock.h"
#include "ksigaction.h"
#ifndef __wasilibc_unmodified_upstream
#include "atomic.h"
#include "firebox_altstack.h"  /* firebox#9PX — per-thread alt-stack TLS state */
/* firebox#47K — the vfork child's pending set; both families use it. */
#include "fbx_vfork_pending.h"
#include "fbx_host_note.h"
#endif
#ifdef __linux__
/* The contract's shapes, so a definition here that drifts from it is a
 * conflicting-types error. */
#include "fbx_host_contract.h"
/* firebox#HJK — the host end of __fbx_sigchld_action_changed (group 2). */
#ifdef __wasm64__
#define __FBX_HOST_MODULE "wasix_64v1"
#else
#define __FBX_HOST_MODULE "wasix_32v1"
#endif
int32_t __imported_fbx_sigchld_action_changed(void)
	__attribute__((__import_module__(__FBX_HOST_MODULE),
	               __import_name__("__fbx_sigchld_action_changed")));
hidden int32_t __fbx_sigchld_action_changed(void)
{
	return __imported_fbx_sigchld_action_changed();
}
#endif

/* firebox#C44 — WEAK reference to pthread_exit so a NON-threaded program is not
 * force-pulled into the thread-start machinery.
 *
 * sigaction.o is UNIVERSALLY linked: crt1 calls __wasi_init_signals (below), so
 * every program drags this TU in. The one caller of pthread_exit here is the
 * #93A SIGCANCEL async-cancel arm in __wasm_signal (pthread_exit(PTHREAD_CANCELED)
 * ~L890). As a STRONG undefined reference that forces the linker to extract
 * pthread_create.o (which defines pthread_exit) -> wasi_thread_start.o ->
 * __wasm_init_tls, a symbol wasm-ld SYNTHESIZES only under --shared-memory. A
 * plain `clang hello.c` link (no -pthread, no --shared-memory) then fails
 * `undefined symbol: __wasm_init_tls`. On wasm32 this is masked because the
 * non-threads sysroot's pthread_create.o is a single-thread stub that never
 * references wasi_thread_start; on wasm64 the SAME threads-built libc.a sits at
 * the non-threads path, so the real thread-start chain gets pulled.
 *
 * Making the reference WEAK is the faithful Linux-parity fix (Inv-2): a
 * non-threaded program links non-threaded and never carries the thread runtime;
 * -pthread opts in. A weak undefined reference does NOT force archive
 * extraction, so a non-threaded link leaves pthread_exit unresolved (address 0),
 * and the cancel arm that would call it is UNREACHABLE without pthreads
 * (self->cancel / self->cancelasync are only ever set by pthread_cancel /
 * pthread_setcanceltype, and SIGCANCEL is never raised in a single-threaded
 * process). A THREADED program calls pthread_create -> pthread_create.o is
 * force-extracted by that strong reference, providing pthread_exit's definition,
 * to which this weak reference binds -> the SIGCANCEL cancel path is fully
 * intact. Harmless on wasm32 (the weak ref binds to the same def whenever the
 * program is threaded; is never reached otherwise). */
extern _Noreturn void pthread_exit(void *) __attribute__((__weak__));

static int unmask_done;

/* Per-signal "a REAL handler is installed" bitmask: bit (sig-1) set ⇔ the
 * guest called sigaction() with a handler that is neither SIG_DFL nor SIG_IGN.
 * Read by __wasm_signal's decision tree and copied out by __get_handler_set.
 *
 * firebox#8B5term: this was `static`. It is now a non-static, export-friendly
 * symbol so the FIREBOX RUNTIME can read the per-signal disposition WITHOUT a
 * guest call. The runtime's only prior handler flag (`signal_set`) is
 * universally true for any wasix-libc program — wasix-libc registers the
 * generic `__wasm_signal` dispatcher at libc init (callback_signal), before
 * main — so it cannot distinguish "SIG_DFL, no handler" (default-terminate)
 * from "user handler installed". The faithful disposition lives HERE, in this
 * bitmask. The threaded link `--export`s this symbol, which makes wasm-ld emit
 * an immutable wasm global holding its linear-memory address; the runtime reads
 * that global once at instance setup and reads the bitmask bytes straight from
 * the live MemoryView. No guest call is involved — critical, because the case
 * that needs the disposition is a thread SPINNING in JIT'd wasm that can never
 * be re-entered cooperatively. With the disposition visible, the runtime can
 * faithfully terminate (rc=128+signo) an undeliverable SIG_DFL default-terminate
 * signal (Linux behavior) instead of hanging forever, while LEAVING the
 * with-handler case alone (the bit is set → the deferred resume-half). */
/* Existing handler words retain their indices. The two version words are
 * immutable; ignore words follow them. No additional exported symbol.
 * firebox#WP1, firebox#A70: two more immutable words, for fbx_host_note.h: its
 * mark, and where in struct pthread the note hangs. */
#define FBX_SIGNAL_WORDS (_NSIG/(8*sizeof(long)))
#define FBX_SIGNAL_MAGIC 0x46425831UL
unsigned long __fbx_handler_set[2*FBX_SIGNAL_WORDS+4] = {
	[FBX_SIGNAL_WORDS] = FBX_SIGNAL_MAGIC,
	[FBX_SIGNAL_WORDS+1] = ~FBX_SIGNAL_MAGIC,
	[2*FBX_SIGNAL_WORDS+2] = FBX_HOST_NOTE_MAGIC,
	[2*FBX_SIGNAL_WORDS+3] = offsetof(struct pthread, result),
};

/* firebox#KKR — the host reads these two to SKIP a BLOCKED signal in its
 * no-handler default-terminate/stop routing (env.rs
 * first_no_handler_default_terminate): a blocked signal must PEND, not
 * terminate, but the host's __fbx_handler_set check alone cannot tell a blocked
 * no-handler signal from a deliverable one. The block mask is PER-THREAD —
 * blocked_sigmask lives in the heap-allocated struct pthread (NOT at tls_base),
 * so the host needs the draining thread's struct base + the field offset:
 *   __fbx_main_pthread — the MAIN thread's struct pthread base, published by
 *     __wasi_init_tp. A SPAWNED thread instead passes its base to the host via
 *     the thread-spawn args (start_args.pthread_self_ptr); only the main thread
 *     has no spawn args, hence this export.
 *   __fbx_blocked_off  — offsetof(struct pthread, blocked_sigmask), so the host
 *     carries no struct-layout knowledge (robust to field reordering).
 * Same posture as __fbx_handler_set: the threaded/edge link --export[-if-defined]s
 * them; the host reads the immutable global = the symbol's linear address, then
 * the bytes from the live MemoryView. Backward-compatible — a host predating the
 * read just ignores them; the guest imports NOTHING new, so wasm built with this
 * libc still instantiates on an older runtime (the fix is simply dormant). */
volatile uintptr_t __fbx_main_pthread;
const uint32_t __fbx_blocked_off = offsetof(struct pthread, blocked_sigmask);

/* firebox#HDH — offsetof(struct pthread, pending_sigs), the PER-THREAD pending
 * bitmask (pthread_impl.h). Mirrors __fbx_blocked_off's posture exactly: the
 * threaded/edge link --export[-if-defined]s it, the host reads the immutable
 * global (= this const's linear address), then the offset value from the live
 * MemoryView — so the host carries no struct-layout knowledge (robust to field
 * reordering), just like the blocked-mask offset above.
 *
 * WHY the host needs it: POSIX fork(2) gives the child an EMPTY pending-signal
 * set — the child inherits the parent's signal DISPOSITIONS and its blocked
 * mask, but NOT its pending signals. Firebox forks by copying the parent's
 * entire linear memory (wasmer SpawnType::CopyMemory), so the child WRONGLY
 * inherits the parent's pended signals in BOTH guest-side pending stores: the
 * process-wide __wasm_pending_sigs[] (sigpending(2)'s authoritative view) and
 * this main thread's per-thread pending_sigs[] (what __wasm_drain_pending_sigs
 * re-raises on a later unblock). The host zeroes both in the child at the
 * proc_fork child rewind — a deterministic post-copy / pre-resume point that a
 * guest-side clear cannot pin in Firebox's cooperative/asyncify runtime (the
 * #HDH Heisenbug: a libc-only _fork_internal clear FAILED clean but PASSED the
 * instant a debug write() perturbed the signal-drain timing). It reads the main
 * thread's struct base from __fbx_main_pthread and this field offset.
 *
 * The process-wide __wasm_pending_sigs[] is already a defined symbol (below);
 * the host reaches it by the SAME --export-if-defined mechanism, no new symbol.
 * Same backward-compat story as __fbx_blocked_off: a host predating the read
 * just ignores it; the guest imports NOTHING new, so wasm built with this libc
 * still instantiates on an older runtime (the fix is simply dormant). */
const uint32_t __fbx_pending_off = offsetof(struct pthread, pending_sigs);

/* firebox#2JV — offsetof(struct pthread, sigsuspend_tick), the PER-THREAD futex
 * word a sigtimedwait/sigwait/sigsuspend waiter parks on (`__timedwait(&self->
 * sigsuspend_tick, ...)`). Exact mirror of __fbx_pending_off's posture: the
 * threaded/edge link --export[-if-defined]s it, the host reads the immutable
 * global (= this const's linear address), then the offset value from the live
 * MemoryView — so the host carries no struct-layout knowledge, just the field
 * offset.
 *
 * WHY the host needs it: when the host PENDS a directed no-handler blocked
 * signal into the target's claim surface (__wasm_pending_sigs + the per-thread
 * pending_sigs) on behalf of a pid-1 tini parked in a bounded
 * `sigtimedwait(&all, &si, &poll)` (env.rs first_no_handler_default_terminate,
 * the #2JV target-drain pend — the cross-process + timed shape the sender-side
 * try_pend_process_directed structurally cannot cover), it must ALSO replicate
 * the last two steps the guest's own __wasm_pend_signal does after the two
 * bitmask ORs: `a_inc(&self->sigsuspend_tick)` + `__wake(&self->sigsuspend_tick,
 * 1, 1)`. Without the tick bump the parked FutexPoller's value-recheck never
 * fires (the word is unchanged), and without the wake nothing re-drives the
 * poll — so the pended signal is never claimed and tini hangs. The host resolves
 * this thread's `struct pthread` base (__fbx_main_pthread / pthread_self_ptr)
 * and adds this field offset to reach the same futex word, then increments it
 * and futex-wakes — byte-identical in effect to the guest's own pend.
 *
 * Same backward-compat story as __fbx_pending_off: a host predating the read
 * just ignores it; the guest imports NOTHING new, so wasm built with this libc
 * still instantiates on an older runtime (the fix is simply dormant). */
const uint32_t __fbx_sigsuspend_off = offsetof(struct pthread, sigsuspend_tick);

/* firebox#GF1 — per-signal sa_flags, host-readable. Written by __libc_sigaction
 * on every disposition change; read by the FIREBOX RUNTIME to detect
 * SA_NOCLDWAIT on the SIGCHLD disposition. POSIX: a parent whose SIGCHLD action
 * carries SA_NOCLDWAIT does NOT accumulate zombie children, and once it has no
 * unwaited children wait()/waitpid() fails with ECHILD. Firebox's zombie table
 * (wasmer #42) and proc_join have no other channel to that flag — the WASI
 * proc_signal/proc_join seams carry no sa_flags — so the guest exposes it here.
 *
 * Same posture as __fbx_handler_set / __fbx_pending_off: the threaded/edge link
 * `--export[-if-defined]`s this symbol, wasm-ld emits an immutable global holding
 * its linear-memory base address, and the host reads the SIGCHLD slot straight
 * from the live MemoryView (no guest call — the parent that must observe the flag
 * is parked in proc_join, not runnable cooperatively). `volatile` so the store is
 * never dead-store-eliminated under LTO: the ONLY reader is the host, invisible to
 * the compiler. `uint32_t` (not `unsigned long`) fixes the element width at 4
 * bytes on BOTH wasm32 and wasm64, so the host reads slot `sig` at `sig*4` without
 * pointer-width knowledge; sa_flags is an `int`, so the value is exact. Indexed by
 * [sig] (not sig-1), mirroring __eintr_handler_callbacks[]. Backward-compatible: a
 * host predating the read ignores it, and the guest imports NOTHING new, so wasm
 * built with this libc still instantiates on an older runtime (fix simply dormant).
 *
 * firebox#KFC — SLOT 0 declares the pending-set model. No signal is numbered 0,
 * so sigaction never writes slot 0 and every earlier libc leaves it 0. This libc
 * stores __FBX_SA0_SHARED_PENDING there: "__wasm_pending_sigs[] is the PROCESS's
 * pending set, held once (the kernel's shared_pending), and a thread's own
 * pending_sigs[] holds only signals directed at that thread (task->pending).
 * Every consumer — sigwait, an unblock drain, a handler's return — claims a
 * process-directed instance by an atomic clear of the process-wide bit."
 * Without that declaration the host cannot tell this libc from one whose drains
 * read the thread's own set alone, which needs a process-directed instance
 * copied into every blocking thread's own set (the #JRS tokens), so it keeps
 * doing that. With it, the host pends a process-directed signal into the
 * process-wide set exactly once and never into a thread's own set.
 * In .data, not .bss, so a fork child (a copy of this memory) and every thread
 * read the same tag; nothing ever writes it again. */
#define __FBX_SA0_SHARED_PENDING 0x31505346u /* "FSP1" */
volatile uint32_t __fbx_sa_flags[_NSIG] = { [0] = __FBX_SA0_SHARED_PENDING };

/* firebox#HBE — SEQLOCK GENERATION for the three objects above. EVEN = settled,
 * ODD = __fbx_replace_action_locked is mid-write. The host samples this before
 * and after reading the mirror and reports CANNOT-MEASURE (None) on ODD or on a
 * mismatch, instead of returning a value that was never logically true.
 *
 * WHY a counter and not a safer store order: MEASURED, no store order is safe in
 * BOTH roles. A false POSITIVE (bit set, no real handler) kills a PID-1 reaper
 * that Linux keeps alive (#Q14); a false NEGATIVE (bit clear, handler exists)
 * terminates a process that HAS a handler. The harm inverts with the process's
 * role, so the only correct answer is to make the torn read DETECTABLE.
 *
 * `volatile` for the same reason as __fbx_sa_flags: the only reader is the host
 * and it is invisible to the compiler, so without it LTO may drop the bumps.
 * `uint32_t` fixes the width at 4 bytes on BOTH wasm32 and wasm64 so the host
 * reads it without pointer-width knowledge.
 *
 * Backward-compatible in both directions: a host predating this ignores the
 * extra export (fix dormant, no regression), and the guest imports nothing new,
 * so a module built with this libc still instantiates on an older runtime. */
volatile uint32_t __fbx_disposition_gen;

#ifdef __wasilibc_unmodified_upstream
#else
static volatile int __eintr_callback_registered = 0;
static volatile struct k_sigaction __eintr_handler_callbacks[_NSIG];
/* Pure futex-protected lock guarding __eintr_handler_callbacks[].
 * MUST NEVER be touched by a_store() or raw writes — that conflates
 * the futex "has waiters" bit (1) with a "signals blocked" flag and
 * deadlocks under re-entrant __wasm_signal dispatch. See issue #24. */
volatile int __eintr_handler_lock[1];
/* _Fork holds it across the copy (_Fork.c, copy_locks). */
hidden volatile int *const __eintr_handler_lockptr = __eintr_handler_lock;

/* Replace one signal action and its host-readable mirrors as one serialized
 * maintenance operation.
 *
 * Contract:
 * - The caller has validated sig and knows the operation will not be rejected.
 * - The caller holds __eintr_handler_lock; this helper must not acquire it.
 * - This helper alone writes __eintr_handler_callbacks[sig] and maintains both
 *   __fbx_handler_set and __fbx_sa_flags so the guest-side state cannot drift.
 * - No code outside this helper may assign __eintr_handler_callbacks[sig] or
 *   __eintr_handler_callbacks[sig].handler.
 */
/* firebox#J13 — a vfork child's dispositions are the CHILD's.
 *
 * Linux's vfork is clone(CLONE_VM|CLONE_VFORK): the child borrows the parent's
 * memory but gets its OWN copy of the signal handlers (no CLONE_SIGHAND), so a
 * child that resets SIGPIPE to SIG_DFL before exec -- CPython's
 * _posixsubprocess does exactly that for restore_signals -- leaves the
 * parent's SIG_IGN alone. Here the dispositions live in this file's memory,
 * which a vfork child shares, so every write the child made used to be the
 * parent's on resume (MEASURED: SIGPIPE SIG_IGN and a SIGUSR1 handler both read
 * back SIG_DFL in the parent, both families).
 *
 * The fix is copy-on-write, keyed on the thread: vfork() (process/vfork.c)
 * fills a record in the parent (__fbx_sig_vfork_prepare) and the child, which
 * runs on that same thread, puts it in force as its first act
 * (__fbx_sig_vfork_enter), so this thread's undo record is non-null exactly
 * while it is the vfork child. The first time the child
 * replaces a signal's action, the parent's action, flags and handler type are
 * saved; __fbx_sig_vfork_close(), on the parent's resume, puts back exactly the
 * signals the child touched. A sibling thread of the parent is not the child,
 * has no record, and its sigaction() during the window stays the parent's, as
 * it would on Linux. The callback registration and the terminating-signal
 * declaration below are per-process too, and are put back the same way. */
static volatile unsigned char __fbx_handler_shape[_NSIG];
struct __fbx_sig_vfork_undo {
	unsigned long dirty[(_NSIG+8*sizeof(long)-1)/(8*sizeof(long))];
	struct k_sigaction action[_NSIG];
	uint32_t flags[_NSIG];
	unsigned char shape[_NSIG];
	int callback_registered;
	int terminating_sig;
	/* The vforking thread's mask: the child runs on this thread's struct
	 * pthread, and its sigprocmask() is its own on Linux too. */
	unsigned long blocked[_NSIG/(8*sizeof(long))];
	/* The vforking thread's handler records (__fbx_handler_frames) at the
	 * vfork: a child that dies inside a handler leaves its own above them. */
	int handler_frames;
	/* abort.c's re-entry marker at the vfork: the child's abort() sets it
	 * to this thread's tid and does not live to clear it. */
	int abort_final_tid;
	/* firebox#3TX -- the vforking thread's inline-delivery depth
	 * (__fbx_inline_delivery_depth): a child killed inside waitpid() never
	 * closes the bracket it opened there, and a depth left above the
	 * parent's turns off every later drain on this thread. MEASURED (static
	 * wasm32 threads noneh, the child killed by SIGALRM in waitpid()): the
	 * parent's blocked, raised, then unblocked SIGUSR1 never ran; Alpine
	 * abbc135a7d39 runs it. */
	int inline_delivery_depth;
	/* firebox#47K -- the child's pending set (struct __fbx_vfork_pend, which
	 * follows this record in the block), and the one it replaced. */
	struct __fbx_vfork_pend *pend, *pend_outer;
	/* The bracket this one was opened inside: a vfork child that vforks, and
	 * how many brackets deep this one is. */
	struct __fbx_sig_vfork_undo *outer;
	int depth;
};
static __FBX_THREAD_LOCAL struct __fbx_sig_vfork_undo *__fbx_sig_undo;
/* firebox#47K -- non-null exactly while this thread is a vfork child: its
 * pending set (see fbx_vfork_pending.h). The words are the record's first
 * member. */
static __FBX_THREAD_LOCAL struct __fbx_vfork_pend *__fbx_vfork_pend;
hidden volatile int *__fbx_vfork_pending_words(void)
{
	return (volatile int *)__fbx_vfork_pend;
}

static void __fbx_replace_action_locked(int sig, const struct k_sigaction *ksa,
	unsigned long user_flags)
{
	unsigned long *word = __fbx_handler_set+(sig-1)/(8*sizeof(long));
	unsigned long bit = 1UL<<(sig-1)%(8*sizeof(long));

	/* firebox#J13: the vfork child's first change to `sig` saves the
	 * parent's action (see __fbx_sig_undo above). */
	struct __fbx_sig_vfork_undo *undo = __fbx_sig_undo;
	if (undo) {
		unsigned long *d = undo->dirty+(sig-1)/(8*sizeof(long));
		if (!(*d & bit)) {
			undo->action[sig] = __eintr_handler_callbacks[sig];
			undo->flags[sig] = __fbx_sa_flags[sig];
			undo->shape[sig] = __fbx_handler_shape[sig];
			/* Marked last: a child killed in between must not have an
			 * unsaved action put back. */
			a_barrier();
			*d |= bit;
		}
	}

	/* firebox#HBE — SEQLOCK WRITE SIDE. The host reads these three separate
	 * objects WITHOUT __eintr_handler_lock (it cannot take a guest lock), so
	 * keeping the stores adjacent was never enough: a host read can still land
	 * between them and observe a state that never logically existed.
	 *
	 * ODD generation = "a write is in progress, do not believe what you read".
	 * The host samples this before and after its read and treats ODD-or-changed
	 * as CANNOT-MEASURE (None), which is the value its consumers already handle
	 * — see env.rs guest_handler_installed and its "Only terminate when we can
	 * PROVE no handler is installed" caller.
	 *
	 * ⚠️ BOTH barriers are load-bearing and neither is redundant. Without the
	 * first, a store may HOIST above the odd-bump and be visible while the
	 * counter still reads even; without the second, a store may SINK below the
	 * even-bump and be missing after the counter says settled. Either way the
	 * protocol still compiles, still looks right, and detects nothing — a
	 * decorative seqlock is worse than none, because it reads as protection.
	 *
	 * ⚠️ Why this helper and only this helper: firebox#YXE/#SCZ (79191a6) made
	 * it the SOLE writer of all three objects, and its contract above says so.
	 * That consolidation is what makes this a bracket instead of an audit — if
	 * a second writer is ever added, it MUST bracket too or the counter lies.
	 *
	 * MEASURED (firebox#NTV, 2026-08-11): the window is not theoretical. The
	 * commit that created this sole-writer site moved libc-test
	 * regression/raise-race from 0-of-9 FAIL to 4-of-4 FAIL on wasm32 while
	 * changing no logic that test executes — i.e. it widened exactly this
	 * window. Fisher exact one-sided p = 0.0014. */
	/* Already odd when a vfork child was killed in this bracket: its parent is
	 * here to put the action back, and leaves the count even. */
	if (!(__fbx_disposition_gen & 1)) __fbx_disposition_gen++;
	a_barrier();

	int ignored = ksa->handler == SIG_IGN;
	__eintr_handler_callbacks[sig] = *ksa;
	if (ksa->handler != SIG_DFL && !ignored)
		a_or_l(word, bit);
	else
		a_and_l(word, ~bit);
	unsigned long *ignore = __fbx_handler_set+FBX_SIGNAL_WORDS+2+(sig-1)/(8*sizeof(long));
	if (ignored) a_or_l(ignore, bit);
	else a_and_l(ignore, ~bit);
	__fbx_sa_flags[sig] = (uint32_t)user_flags;

	a_barrier();
	__fbx_disposition_gen++;
}

/* firebox#35F — the process-wide `__wasm_signals_blocked` flag that used to
 * live here is GONE. __block_all_sigs/__block_app_sigs now fold into the
 * calling thread's `struct pthread::blocked_sigmask` (block.c), which is what
 * POSIX means by a signal mask; a process-wide flag let thread A's block
 * window swallow thread B's handler (firebox#NHJ). Every gate that read the
 * flag now reads the per-thread `__wasm_thread_sig_blocked()` alone.
 *
 * Process-wide pending-signal bitmask. Bit (sig-1) set means a signal
 * was raised during a blocked window and needs redelivery at
 * __restore_sigs time. Implemented as an array of ints for a_or /
 * a_and_l atomics; musl's sigset_t semantics (bit N-1) mirrored. */
#define __WASM_PENDING_WORDS ((_NSIG + 31) / 32)
volatile int __wasm_pending_sigs[__WASM_PENDING_WORDS];

/* firebox#XH1 — THE INLINE-DELIVERY WINDOW: depth of nested
 * __wasm_inline_delivery_begin() brackets currently open on THIS thread.
 *
 * ── WHAT IT IS ────────────────────────────────────────────────────────────
 * A bracket a blocking libc syscall wrapper wraps around its host call. While
 * the bracket is open, a host-initiated __wasm_signal() does NOT run the
 * handler — it PENDS the signal and returns. The matching
 * __wasm_inline_delivery_end() then dispatches everything that pended, by
 * calling __wasm_signal() DIRECTLY from guest code, on the guest stack, inside
 * _start's own invocation.
 *
 * ── THE DEFECT IT CLOSES (firebox#XH1 / #EE1 / #FWP) ──────────────────────
 * A blocking syscall (`waitpid` -> __wasi_proc_join) parks in the host's
 * block_on. firebox#VHC fences guest dispatch there by construction, so a
 * signal that arrives is refused a dispatch and the syscall resolves EINTR.
 * firebox#EE1's `dispatch_fence_deferred_signals` then runs the handler in the
 * syscall's own epilogue — a NESTED host invocation of __wasm_signal, made
 * from inside the host frame that has not yet returned to the guest.
 *
 * For a handler that RETURNS, that nested invocation is fine and is what #EE1
 * measured working. For a handler that does NOT return it is not: bash's
 * `trap … TERM` ends in sh_longjmp(wait_intr_buf), which must unwind past the
 * waitpid frame. Out of a nested invocation that longjmp has to cross a host
 * frame; out of an ordinary guest call it is a plain guest longjmp. So the
 * signal reaches pid 1 (#FWP fixed the routing) and STILL never runs its trap.
 *
 * ── WHY THIS SHAPE, AND NOT __wasm_pending_sigs' OWN DRAINER ──────────────
 * __wasm_drain_pending_sigs (above) looks like the answer and is not: it
 * re-raises each pending bit through __wasi_thread_signal, and the host SKIPS
 * do_pending_operations for a self-targeted nudge (wasmer
 * thread_signal.rs) — so the re-raise only re-QUEUES, and the eventual
 * dispatch is a host-side nested invocation again, i.e. the exact shape above.
 *
 * The working precedent is __wasm_deliver_pending_rt_inline (below), which
 * calls __wasm_signal(s) DIRECTLY from guest code for exactly this reason and
 * says so in its own comment. This generalises that precedent off the RT
 * signal range and onto the EINTR-return boundary; it is that named shape
 * widened, not a new mechanism.
 *
 * ── WHY TLS, NOT `struct pthread` ─────────────────────────────────────────
 * Identical argument to __fbx_altstack_depth (firebox_altstack.h): growing
 * `struct pthread` changes its size/ABI for every TU that allocates or walks
 * it, so a partial rebuild of only the signal TUs would read past the end of a
 * pthread allocated by the un-rebuilt allocator. TLS carries the storage in
 * the per-thread TLS block instead, independent of that layout — and the host
 * reads `struct pthread` field offsets (__fbx_pending_off,
 * __fbx_blocked_off, __fbx_sigsuspend_off) by offsetof, so a layout change
 * here would also be a host-visible ABI break.
 *
 * A DEPTH, not a flag, so a nested bracket (a wrapper whose retry re-enters
 * another bracketed wrapper) only dispatches when the OUTERMOST one closes.
 * Zero-initialised TLS => "no window open", correct for every new thread. */
__FBX_THREAD_LOCAL int __fbx_inline_delivery_depth;

/* firebox#R3M — WHICH signal's SIG_DFL default action is terminating this
 * process. 0 == "no default-action polyfill has run", i.e. any process exit
 * you observe is the program's OWN exit.
 *
 * ── THE DEFECT THIS EXISTS TO KILL ────────────────────────────────────────
 * The SIG_DFL default-action polyfill below terminates via abort() ->
 * _Exit(127) (musl/src/exit/abort.c). The host recognised that termination by
 * the exit code alone (`code.raw() == 127` in wasmer's env.rs), so a USER
 * handler that legitimately ends the process with `_exit(127)` was
 * INDISTINGUISHABLE from the polyfill and was reported to the parent as
 * WIFSIGNALED/WTERMSIG=SIGABRT. Linux reports WIFEXITED/WEXITSTATUS=127.
 * MEASURED 2026-08-08, deterministic 4/4; `_exit(126)` from the same handler
 * came back byte-correct, which is what proves the hole is the sentinel VALUE
 * and not handler exits in general.
 *
 * The exit code provably cannot carry the discriminator: the polyfill's
 * `_Exit(127)` and a user handler's `_exit(127)` are the same 8 bits. So the
 * guest — the only party that KNOWS a default action ran — declares it.
 *
 * ── WHY A DATA GLOBAL AND NOT A NEW IMPORT ────────────────────────────────
 * Same mechanism as the seven #8YM disposition symbols: `.export_name` makes
 * wasm-ld emit an immutable global holding this object's LINEAR ADDRESS, and
 * the host reads the 4 bytes straight from the live MemoryView. No new import,
 * so invariant 8's ABI surface (the wasix/WASI import namespace) is untouched
 * and a module built with this libc still instantiates on an older runtime —
 * the fix is simply dormant there. `int` (not `long`) fixes the width at 4
 * bytes on BOTH wasm32 and wasm64, so the host needs no pointer-width
 * knowledge, exactly like __fbx_sa_flags.
 *
 * ── FIRST-WINS IS LOAD-BEARING, NOT AN OPTIMISATION ───────────────────────
 * terminate_handler(SIGTERM) calls abort(), which raises SIGABRT, whose own
 * SIG_DFL default action is core_handler — so a LAST-wins store would
 * overwrite SIGTERM with SIGABRT and report the wrong WTERMSIG for every
 * plain default-action termination. The `a_cas(.., 0, sig)` records the
 * OUTERMOST default action, which is the one that killed the process; the
 * nested SIGABRT that abort() manufactures declines. A user handler that
 * calls abort() DIRECTLY leaves the field 0 until core_handler(SIGABRT)
 * claims it, so that case still reports SIGABRT — which is what Linux does
 * and what firebox#B7D designed.
 *
 * ⚠️ NOT RESET ANYWHERE, ON PURPOSE. Every writer is on a path that ends in
 * _Exit; a non-zero value means "this process is dying of that signal" and it
 * has no later reader to mislead. A reset would open a window where the
 * polyfill has run and the field reads 0 — the exact false success this
 * removes. The one exception is a vfork child's _Exit, which returns into the
 * PARENT: __fbx_sig_vfork_close puts back the parent's value (firebox#J13), and
 * the parent never ran the polyfill, so no such window opens. */
volatile int __fbx_terminating_sig;

/* Record the OUTERMOST default action. See __fbx_terminating_sig above for why
 * this is a CAS against 0 and not a store.
 *
 * ⚠️ NOT static, and abort() is the reason — MEASURED 2026-08-08. The obvious
 * design puts every writer in this file (core_handler/terminate_handler) and
 * assumes abort() is covered because it raises SIGABRT, whose default action IS
 * core_handler. IT IS NOT COVERED. A user handler calling abort() is already
 * inside __wasm_signal dispatch, and the host REFUSES a nested dispatch
 * (firebox#912), so the raise never delivers and abort() falls straight through
 * to _Exit(127) with core_handler never entered. Measured as an arm-3
 * REGRESSION on #R3M's own litmus: a handler that aborts reported WIFEXITED=127
 * where Linux (and firebox#B7D) say WIFSIGNALED/SIGABRT. abort() therefore
 * declares for itself; see libc-top-half/musl/src/exit/abort.c. */
__attribute__((__visibility__("hidden")))
void __fbx_note_terminating(int sig)
{
	a_cas((volatile int *)&__fbx_terminating_sig, 0, sig);
}

/* firebox#8YM — the disposition surface is authored BY THE LIBC, not by each
 * consumer's link line.
 *
 * The seven symbols below are the host's ONLY window onto a signal's real
 * disposition: the guest installs one generic __wasm_signal dispatcher at libc
 * init, so from outside the module "SIG_DFL, no handler" and "user handler
 * installed" are indistinguishable. The host reads the truth out of these
 * objects' linear addresses via a non-executing MemoryView read.
 *
 * Until #8YM that surface existed only when a consumer passed
 * `-Wl,--export-if-defined=<sym>` for each symbol on its OWN link line. A user
 * who runs `git clone X && cd X && cmake . && make` inside `firebox run`
 * passes no such flag, so guest_handler_installed() returned None, the host
 * declined to terminate, and the program silently got UNFAITHFUL default
 * signal semantics. That is invariant 0: the faithful fix lives in the
 * substrate or invisibly in the toolchain we ship, NEVER on the user's command
 * line — and the correct denominator is every link that uses this libc, not
 * every build script somebody remembered to edit.
 *
 * `.export_name <sym>, <name>` sets WASM_SYMBOL_EXPORTED on the DATA symbol in
 * this object's linking-section entry, so wasm-ld exports it with no
 * command-line flag at all. sigaction.o is universally linked (crt1 calls
 * __wasi_init_signals below), so every program that links this libc carries
 * the surface. The export is an immutable global holding the symbol's linear
 * address — the exact shape the host already reads — so there is no new
 * import, no ABI change, and an older host simply ignores the extra exports.
 * Because it is a STATIC property of the module, a fork child that never
 * reruns CRT init still carries it.
 *
 * ⚠️ THE SET IS DEFINED IN BASH, AND THIS IS ITS SECOND HOME. The one home is
 * `scripts/lib/fbx-disposition-exports.sh:FBX_DISPOSITION_SYMBOLS` in the
 * firebox repo; a C translation unit in this fork cannot source it. These
 * lines were GENERATED from that variable, not retyped. Adding a symbol there
 * requires adding it here — `scripts/check-disposition-exports.sh` measures
 * the artifact and fails closed if you don't, which is what keeps the two
 * homes honest.
 *
 * ⚠️ DO NOT DELETE THESE BECAUSE A MEASUREMENT SHOWS THEM REDUNDANT. The
 * `libc.so` link line currently passes `--export-all`, which masks the
 * directive there (measured: identical export count with and without). The
 * directive is what makes the property survive anyone tightening that flag,
 * and what makes it true of a libc.so built by any other recipe. */
__asm__(".export_name __fbx_handler_set, __fbx_handler_set");
__asm__(".export_name __fbx_main_pthread, __fbx_main_pthread");
__asm__(".export_name __fbx_blocked_off, __fbx_blocked_off");
__asm__(".export_name __wasm_pending_sigs, __wasm_pending_sigs");
__asm__(".export_name __fbx_pending_off, __fbx_pending_off");
__asm__(".export_name __fbx_sigsuspend_off, __fbx_sigsuspend_off");
__asm__(".export_name __fbx_sa_flags, __fbx_sa_flags");

/* firebox#R3M — the eighth exported symbol, and DELIBERATELY NOT a member of
 * FBX_DISPOSITION_SYMBOLS. That set is the LINK-FLAG list graded fleet-wide by
 * `scripts/check-disposition-exports.sh`; adding a symbol to it declares every
 * one of the 88 already-built artifacts newly defective and owes 88 ledger
 * rows for a flag that is a NO-OP on this libc anyway (the `.export_name`
 * directive is what exports these, measured on #R3M's own witness: flagged and
 * unflagged links are byte-identical). It has its own paired list —
 * FBX_TERMINATION_SYMBOLS in scripts/lib/fbx-disposition-exports.sh, pinned to
 * the host's FBX_TERMINATION_ADDR_GLOBALS by
 * scripts/check-disposition-host-parity.sh's second axis — so the #5KY
 * two-lists-that-nobody-compares defect is not reintroduced. It joins the
 * fleet census at #154 Phase 1, when the fleet is rebuilt and the rows would
 * be `ok` rather than debt. */
__asm__(".export_name __fbx_terminating_sig, __fbx_terminating_sig");

/* firebox#HBE — the NINTH exported symbol, and like #R3M's eighth it is
 * DELIBERATELY NOT a member of FBX_DISPOSITION_SYMBOLS, for the identical
 * reason: that set is the LINK-FLAG list graded fleet-wide by
 * `scripts/check-disposition-exports.sh`, so adding a member declares every
 * already-built artifact newly defective and owes a ledger row each — for a
 * flag that is a NO-OP on this libc, since `.export_name` is what actually
 * exports these.
 *
 * It has its own paired list, `FBX_SEQLOCK_SYMBOLS` in
 * scripts/lib/fbx-disposition-exports.sh, pinned to the host's
 * FBX_SEQLOCK_ADDR_GLOBALS by axis 4 of
 * scripts/check-disposition-host-parity.sh — so the #5KY
 * two-lists-that-nobody-compares defect is not reintroduced.
 *
 * ⛔ THAT AXIS IS REQUIRED, NOT OPTIONAL, and this symbol is the one where
 * skipping it is worst. If the host resolves __fbx_handler_set but silently
 * fails to resolve THIS, the seqlock either never fires (silently unprotected)
 * or always fires (every read None, so the host never terminates on a real
 * SIG_DFL). Both failure modes are silent, and they are OPPOSITE. */
__asm__(".export_name __fbx_disposition_gen, __fbx_disposition_gen");

/* SA_NODEFER in-handler recursion guards: per-signal depth counters.
 * Written only from within __wasm_signal, so no atomic needed — the
 * WASM runtime delivers signals serially to a single thread and we
 * guard re-entrant dispatch via the SA_NODEFER check below.
 * firebox#TW2: this array is itself process-wide and has the same
 * thread-locality defect firebox#35F fixed for the block mask — thread
 * A inside a handler makes thread B pend its own. Tracked separately. */
/* firebox#TW2 — __FBX_THREAD_LOCAL, not process-wide.
 *
 * This array records "is THIS thread currently running the handler for sig",
 * and all five accesses below want the calling thread's copy:
 *   :1365 the recursion gate that decides pend-vs-dispatch
 *   :1369 / :1638 the enter/leave pair
 *   :1697 __wasm_deliver_pending_rt_inline's skip
 *   :1797 __wasm_raise_self's skip
 * At file scope, thread A inside a handler made thread B PEND its own signal
 * instead of running it. On Linux the equivalent state is `current->blocked`,
 * restored by sigreturn and invisible to every other task, so B's handler runs
 * immediately. Ours failed OPEN and SILENT: B's select() returns EINTR with no
 * handler having run, indistinguishable from a handler that ran and did
 * nothing, and the guest gets blamed. Invariant 0.
 *
 * The old justification -- "the WASM runtime delivers signals serially to a
 * single thread" -- is the error: delivery is serial PER THREAD, not per
 * process, and every gate upstream of :1365 is already per-thread post-#35F.
 *
 * Same class and same fix shape as #35F (block mask) and #VYD, which moved
 * in_handler_depth into `struct pthread`. TLS is sufficient here and strictly
 * cheaper: no host reader exists (no .export_name, no Rust reader), so this
 * needs no __fbx_*_off export and no check-disposition-host-parity row.
 * Invariant 4 holds by construction -- _NSIG is 65 at both widths and TLS DATA
 * reads identically at both (arch/wasm64/pthread_arch.h, the resolved #796
 * finding); direct precedent is __fbx_altstack_depth in this same dispatch
 * path. Under __FIREBOX_NO_THREADS__ the macro degenerates to plain static,
 * where per-thread and per-process are the same statement. */
static __FBX_THREAD_LOCAL int __wasm_in_handler[_NSIG];

/* firebox signal-mask machinery — per-signal "a handler is currently
 * executing on SOME thread for this signal, and it was installed with
 * SA_NODEFER" flag. Distinct from __wasm_in_handler[] (which is only
 * maintained for the NON-NODEFER case, as its sole job is the
 * defer-recursion guard). __wasm_nodefer_active[] is maintained for
 * the SA_NODEFER case and read by raise()/pthread_kill() (via
 * __wasm_raise_self) to decide whether a self-raise of `sig` must be
 * dispatched SYNCHRONOUSLY in-guest.
 *
 * WHY a synchronous in-guest dispatch is required: POSIX SA_NODEFER
 * means the handled signal is NOT blocked while its handler runs, so a
 * raise() of that same signal from inside the handler must re-enter the
 * handler IMMEDIATELY (before raise() returns) — Linux delivers the
 * tkill on the syscall return path, nesting the handler synchronously.
 * Firebox's normal delivery path routes raise() → host
 * __wasi_thread_signal → host __wasm_signal, but the host refuses a
 * NESTED dispatch on a thread already in signal-dispatch (firebox#912's
 * `in_signal_dispatch` guard, which prevents the dispatcher's
 * __eintr_handler_lock-acquire syscalls from self-deadlocking) and
 * DEFERS the re-raise to the next syscall boundary. That defers — and
 * for a program that exits straight after the outer handler returns,
 * effectively drops — the synchronous re-entry SA_NODEFER mandates
 * (Open POSIX sigaction/22-*: handler must reenter while inside_handler
 * is still set). The faithful fix is to dispatch the re-raise in-guest,
 * synchronously, here: __wasm_signal releases __eintr_handler_lock
 * BEFORE calling the handler, so a nested __wasm_signal from the handler
 * body re-acquires it uncontended — it does NOT hit the #912 deadlock
 * window (which is specifically the futex_register_held syscall issued
 * from INSIDE the lock's own acquire). Serial single-thread delivery
 * makes file scope safe; a per-signal counter handles legitimate
 * SA_NODEFER recursion depth. */
static volatile int __wasm_nodefer_active[_NSIG];

/* firebox#QY4 — what each handler dispatch on this thread has changed and not
 * yet put back, so a longjmp/siglongjmp out of the handler can put it back.
 *
 * Linux keeps no "handler running" state outside the stack: a longjmp out of
 * a handler abandons its frames and the kernel's only record of the delivery,
 * the signal mask, stays as the handler left it (setjmp(3)) unless siglongjmp
 * restores the saved one. This dispatcher keeps four more pieces, all set on
 * the way in and cleared on the way out of __wasm_signal: the
 * __wasm_in_handler recursion guard, the SA_NODEFER count, the thread's
 * in_handler_depth and the alternate-stack depth. A jump past the way out
 * leaves them set, and a set __wasm_in_handler[sig] PENDS every later
 * delivery of `sig` for the rest of the program: the handler runs once and
 * never again (measured: bash's SIGINT trap, a second SIGALRM).
 *
 * So each dispatch records, on a per-thread stack, which of the four it set;
 * setjmp notes the stack's depth when it captures (__wasilibc_setjmp keeps it
 * in a local, which the rewind restores with the context), and on its longjmp
 * return undoes every record above that depth (__fbx_sigjmp_unwind_handlers).
 * The depth is exact where a stack-pointer comparison is not: it is the same
 * on the alternate stack, and a jump into a context captured inside a handler
 * keeps that handler's own record.
 *
 * Deeper than __FBX_HANDLER_FRAMES nested dispatches (only SA_NODEFER
 * recursion reaches it) are counted but not recorded, so a jump out of those
 * cannot undo them. */
#define __FBX_HANDLER_FRAMES 64
struct __fbx_handler_frame {
	int sig;
	unsigned char in_handler, nodefer, depth, alt, host_entry;
};
static __FBX_THREAD_LOCAL struct __fbx_handler_frame __fbx_handler_frames[__FBX_HANDLER_FRAMES];
static __FBX_THREAD_LOCAL volatile int __fbx_handler_frame_count;

static struct __fbx_handler_frame *__fbx_handler_frame_push(int sig, int host_entry) {
	int i = __fbx_handler_frame_count++;
	if (i >= __FBX_HANDLER_FRAMES) return 0;
	__fbx_handler_frames[i] = (struct __fbx_handler_frame){
		.sig = sig,
		.host_entry = host_entry
	};
	return &__fbx_handler_frames[i];
}

static void __fbx_handler_frame_pop(void) {
	if (__fbx_handler_frame_count > 0) __fbx_handler_frame_count--;
}

/* firebox#QY4 — the record depth setjmp keeps with each context. */
int __fbx_sigjmp_handler_depth(void) {
	return __fbx_handler_frame_count;
}

/* firebox#C2Q / #HPT — POSIX realtime-signal queuing (depth + FIFO si_value).
 *
 * POSIX requires that a signal in the SIGRTMIN..SIGRTMAX range queued with
 * sigqueue(2) DELIVERS ONCE PER QUEUED INSTANCE, in FIFO order, each carrying
 * the application's `union sigval` (si_value), si_code == SI_QUEUE, and the
 * sender's si_pid/si_uid. (Standard signals 1..31 instead COALESCE — at most
 * one instance pends — which the existing one-bit-per-signal pending mask
 * already models faithfully; only RT signals need a real queue.)
 *
 * Two facts force this queue to live HERE, in the guest libc, rather than in
 * the existing pending bitmask or in the host:
 *   1. The pending store (self->pending_sigs[] / __wasm_pending_sigs[]) is a
 *      BITMASK — one bit per signal. It records presence, not depth, and has
 *      no slot for si_value. Queuing SIGRTMAX ten times sets one bit once, so
 *      both the count (10) and every value (1..10) are lost. That is the
 *      "Got signal 0, expected 1" failure (sigaction/29-1, #HPT) and the
 *      "queued 1x instead of N" depth loss (sigqueue/4-1, /8-1).
 *   2. The WASI signal seam carries NO payload in either direction:
 *      __wasi_thread_signal / __wasi_proc_signal take (tid/pid, signal) only,
 *      and the host->guest dispatch is __wasm_signal(int sig) — the number
 *      alone. So for a SELF-directed sigqueue (every queuing witness:
 *      sigqueue(getpid(),...)), the value never needs to cross the seam — it
 *      is already in the sender's (== receiver's) guest memory. We keep the
 *      full siginfo record locally in this ring; sigqueue ENQUEUES it before
 *      nudging the host, and the delivery consumers (the SA_SIGINFO async
 *      dispatch in __wasm_signal, and the synchronous sigtimedwait/sigwaitinfo
 *      accept) DEQUEUE it. (CROSS-PROCESS sigqueue si_value still needs a host
 *      signal-queue assist — that is #27M, a deliberate WASI-ABI extension,
 *      out of scope for this guest-only fix; sigqueue/1-1, sigwaitinfo/8-1.)
 *
 * The host coalesces the N self-nudges into a SINGLE __wasm_signal dispatch
 * (WasiThread::signal dedups its pending Vec — wasmer os/task/thread.rs), so
 * the guest, which owns the depth, redelivers the full ring on that one
 * dispatch (the drain loop in __wasm_signal below). One ring per RT signal
 * gives intra-signal FIFO; the existing low-to-high signal scan gives
 * inter-signal ordering (POSIX: lowest-numbered RT signal first).
 *
 * Inv 8 (upstream-ABI compat): this is a pure guest-libc data structure — the
 * WASI imports are untouched, so prebuilt wasmer.io artifacts still run. */
#define __FBX_RTSIG_MIN   35              /* == __libc_current_sigrtmin() */
#define __FBX_RTSIG_MAX   (_NSIG - 1)     /* 64 == __libc_current_sigrtmax() */
#define __FBX_RTSIG_N     (__FBX_RTSIG_MAX - __FBX_RTSIG_MIN + 1)   /* 30 */
/* firebox#VYD — per-signal RT queue depth. Raised 32 -> 128: regression/raise-race
 * cross-thread-kills a compute-bound worker 100x on ONE RT signal, so up to ~100
 * instances can be queued on a single signo before a drain point runs. 128 = the
 * test's worst case + margin. This is our RLIMIT_SIGPENDING analog (over-cap policy
 * in __fbx_rtsigq_push: EAGAIN for SI_QUEUE, degrade-to-coalesce for SI_USER/SI_TKILL
 * — both Linux-faithful). BSS cost: 30 sigs * 128 * sizeof(ent) ~= 92KB static, fine
 * in wasm linear memory. sysconf(_SC_SIGQUEUE_MAX) still reports the POSIX floor (32). */
#define __FBX_SIGQ_DEPTH  128             /* >= _POSIX_SIGQUEUE_MAX (32); #VYD RLIMIT_SIGPENDING analog */

/* Field names deliberately avoid si_pid/si_uid/si_value: those are <signal.h>
 * accessor MACROS for siginfo_t (e.g. si_pid ->
 * __si_fields.__si_common.__first.__piduid.si_pid), so a struct member named
 * `si_pid` would macro-expand to garbage. We store under plain names and copy
 * into the siginfo_t via the macros on the consumer side. */
struct __fbx_sigq_ent {
	union sigval value;
	int   code;
	pid_t pid;
	uid_t uid;
	/* firebox#SGV — the POSIX timer that generated an SI_TIMER record (its
	 * timer_t value), so the consumer can report si_timerid/si_overrun and
	 * settle exactly that timer. 0 for every other code. */
	int   timer;
	/* firebox#282: the thread it was sent to, or 0 for the process. */
	struct pthread *to;
};
struct __fbx_sigq {
	/* Every dispatch takes it. A loop or a host call while it is held is where the
	 * host starts a handler, which then waits for its own thread: only with all
	 * signals blocked (__fbx_sigq_lock). */
	volatile int lock[1];
	int head;               /* index of the FIFO head */
	int count;              /* live entries (0..__FBX_SIGQ_DEPTH) */
	struct __fbx_sigq_ent ent[__FBX_SIGQ_DEPTH];
};
static struct __fbx_sigq __fbx_rtsigq[__FBX_RTSIG_N];

/* firebox#SGV — the siginfo of a pending STANDARD signal (1..31).
 *
 * A standard signal does not queue, but on Linux its one pending instance still
 * carries a siginfo: the one it was generated with. Later instances while it is
 * pending are discarded whole (kernel legacy_queue), so the first one wins.
 * MEASURED on alpine:3.24 and debian:trixie: sigqueue(getpid(), SIGUSR1, 77)
 * gives an SA_SIGINFO handler si_code SI_QUEUE and si_value 77. An aio
 * completion signalled with SIGUSR2 gives SI_ASYNCIO and its sigev_value.
 * Firebox kept records for RT signals only, so these read SI_USER and 0.
 *
 * One slot per standard signal, first-wins. Only producers with something to
 * report store here (SI_QUEUE, SI_ASYNCIO, SI_MESGQ). kill(), raise() and
 * pthread_kill() store nothing, because the consumer's no-record default is
 * already their SI_USER. Timers store nothing either: an expiry's
 * SI_TIMER/si_overrun is filled at consumption by
 * __fbx_timer_signal_consumed, which owns the timer's state.
 *
 * Every guest consumption point empties the slot (__fbx_dispatch_signal on
 * every arm that delivers, the unblock drain's hand-off of a default action to
 * the host, and sigtimedwait), so a record does not outlive its instance.
 * Same residual as the RT rings (#YBR): an instance the host disposes of
 * without entering the guest leaves its record behind. */
struct __fbx_stdsigq {
	volatile int lock[1];   /* as above: no loop, no host call while it is held */
	int full;
	struct __fbx_sigq_ent ent;
};
static struct __fbx_stdsigq __fbx_stdsigq[32];

/* firebox#47K -- a vfork child's pending set (fbx_vfork_pending.h): its
 * pending words, and the siginfo records behind them, which for the process
 * are the two tables above. The child has one thread and signals reach a
 * guest only at its host calls, so no lock.
 *
 * One queue for every realtime signal, in arrival order; a signal's records
 * are taken oldest first. Its depth is POSIX's floor for the whole process
 * (_POSIX_SIGQUEUE_MAX, what sysconf(_SC_SIGQUEUE_MAX) reports); past it
 * sigqueue() fails EAGAIN, as past the tables' depth. The parent's tables are
 * not used: its other threads queue into them through the window. */
#define __FBX_VFORK_SIGQ 32
struct __fbx_vfork_pend {
	volatile int words[(_NSIG + 31) / 32];
	unsigned std_full;
	struct __fbx_sigq_ent std[32];
	int rt_count;
	struct { int sig; struct __fbx_sigq_ent ent; } rt[__FBX_VFORK_SIGQ];
	/* The child's own host thread (__fbx_self_delivery_tid), once asked. */
	__wasi_tid_t own_tid;
};

static inline int __fbx_sig_is_rt(int sig) {
	return sig >= __FBX_RTSIG_MIN && sig <= __FBX_RTSIG_MAX;
}

static inline int __fbx_sig_is_std(int sig) {
	return sig >= 1 && sig <= 31;
}

/* firebox#SGV — codes whose siginfo differs from the consumer's SI_USER
 * default, i.e. worth keeping for a standard signal.
 * firebox#YZ2 — SI_USER and SI_TKILL too: a self-directed kill() or raise()
 * records the caller's pid and uid, which the default (pid 0, uid 0) does not
 * carry, and raise() is SI_TKILL on Linux, not SI_USER. */
static inline int __fbx_std_code_kept(int code) {
	return code == SI_QUEUE || code == SI_ASYNCIO || code == SI_MESGQ ||
	       code == SI_USER || code == SI_TKILL;
}

static int __fbx_stdsigq_take(int sig, struct __fbx_sigq_ent *out) {
	struct __fbx_vfork_pend *vp = __fbx_vfork_pend;
	if (vp) {
		if (!(vp->std_full & 1u << sig)) return 0;
		if (out) *out = vp->std[sig];
		vp->std_full &= ~(1u << sig);
		return 1;
	}
	struct __fbx_stdsigq *q = &__fbx_stdsigq[sig];
	int got = 0;
	if (!q->full) return 0;
	LOCK(q->lock);
	if (q->full) {
		if (out) *out = q->ent;
		q->full = 0;
		got = 1;
	}
	UNLOCK(q->lock);
	return got;
}

/* firebox#SGV — consume (and discard) the pending record of `sig`, at a
 * consumption point that delivers no siginfo. RT records are left alone: they
 * carry depth and their dispatch arms pop them. */
static void __fbx_stdsigq_discard(int sig) {
	if (__fbx_sig_is_std(sig)) (void)__fbx_stdsigq_take(sig, 0);
}

/* Enqueue one queued siginfo record for RT signal `sig` (FIFO tail). A
 * standard signal keeps at most one record (first wins; see __fbx_stdsigq),
 * and only for the codes __fbx_std_code_kept names; otherwise this is a no-op
 * returning 0 so the caller proceeds with the coalescing delivery. Returns 0
 * on success, -1 if an RT signal's queue is full (caller maps to EAGAIN, the
 * POSIX sigqueue over-limit error).
 * The lock is held only across the tiny record copy — never across a handler
 * call — so it cannot deadlock the cooperative dispatcher. */
int __fbx_rtsigq_push_timer(int sig, union sigval value, int code,
                            pid_t pid, uid_t uid, int timer);

int __fbx_rtsigq_push(int sig, union sigval value, int code,
                      pid_t pid, uid_t uid) {
	return __fbx_sigq_push(0, sig, value, code, pid, uid, 0);
}

/* firebox#SGV — __fbx_rtsigq_push carrying the generating timer (SI_TIMER). */
int __fbx_rtsigq_push_timer(int sig, union sigval value, int code,
                            pid_t pid, uid_t uid, int timer) {
	return __fbx_sigq_push(0, sig, value, code, pid, uid, timer);
}

/* firebox#282: Linux has one queue for each thread and one for the process.
 * Here they share the table, and a record says which it is in. A standard
 * signal's one slot is shared too (it has no depth to get wrong). */
hidden int __fbx_sigq_push(struct pthread *to, int sig, union sigval value, int code,
                           pid_t pid, uid_t uid, int timer) {
	struct __fbx_vfork_pend *vp = __fbx_vfork_pend;
	if (vp) {
		struct __fbx_sigq_ent e = { .value = value, .code = code, .pid = pid,
		                            .uid = uid, .timer = timer, .to = to };
		if (__fbx_sig_is_std(sig)) {
			if (__fbx_std_code_kept(code) && !(vp->std_full & 1u << sig)) {
				vp->std[sig] = e;
				vp->std_full |= 1u << sig;
			}
			return 0;
		}
		if (!__fbx_sig_is_rt(sig)) return 0;
		if (vp->rt_count >= __FBX_VFORK_SIGQ) return -1;
		vp->rt[vp->rt_count].sig = sig;
		vp->rt[vp->rt_count].ent = e;
		vp->rt_count++;
		return 0;
	}
	if (__fbx_sig_is_std(sig)) {
		if (!__fbx_std_code_kept(code)) return 0;
		struct __fbx_stdsigq *sq = &__fbx_stdsigq[sig];
		LOCK(sq->lock);
		if (!sq->full) {
			sq->ent.value = value;
			sq->ent.code  = code;
			sq->ent.pid   = pid;
			sq->ent.uid   = uid;
			sq->ent.timer = timer;
			sq->full = 1;
		}
		UNLOCK(sq->lock);
		return 0;
	}
	if (!__fbx_sig_is_rt(sig)) return 0;
	struct __fbx_sigq *q = &__fbx_rtsigq[sig - __FBX_RTSIG_MIN];
	int rc = 0;
	LOCK(q->lock);
	if (q->count >= __FBX_SIGQ_DEPTH) {
		rc = -1;
	} else {
		int tail = (q->head + q->count) % __FBX_SIGQ_DEPTH;
		q->ent[tail].value = value;
		q->ent[tail].code  = code;
		q->ent[tail].pid   = pid;
		q->ent[tail].uid   = uid;
		q->ent[tail].timer = timer;
		q->ent[tail].to    = to;
		q->count++;
	}
	UNLOCK(q->lock);
	return rc;
}

/* Dequeue the FIFO-head queued record for RT signal `sig` into *si (clearing
 * *si first, then setting si_signo/si_code/si_value/si_pid/si_uid). Returns 1
 * if a record was dequeued, 0 if the queue was empty (caller builds the
 * minimal SI_USER siginfo for a raise()/kill()-delivered RT signal that
 * carries no queued value). The lock is dropped before *si is populated.
 * firebox#SGV — a standard signal's single record (__fbx_stdsigq) is popped
 * the same way. An SI_TIMER record reports si_timerid (si_overrun is filled
 * by __fbx_timer_signal_consumed at the consumption point). */
int __fbx_rtsigq_pop_si(int sig, siginfo_t *si) {
	return __fbx_sigq_take(sig, si, FBX_SIGQ_MINE) != 0;
}

/* A loop is a place where the host can start a handler, which would wait for
 * the queue's lock that its own thread holds. So all signals are blocked before
 * the lock is taken (as for #HXF). One that comes meanwhile is marked pending,
 * and who calls these functions calls __wasm_drain_pending_sigs() afterwards.
 * Not here: between a record that was taken and its handler's frame no other
 * handler may run. */
static void __fbx_sigq_lock(struct __fbx_sigq *q, unsigned long *mask) {
	__block_all_sigs(mask);
	LOCK(q->lock);
}

static inline void __wasm_restore_handler_mask(const unsigned long *saved);

static void __fbx_sigq_unlock(struct __fbx_sigq *q, const unsigned long *mask) {
	UNLOCK(q->lock);
	__wasm_restore_handler_mask(mask);
}

/* The place, from the head, of the record that `whose` names, or -1. With the
 * queue's lock. A thread's own come before the process's, as on Linux. */
static int __fbx_sigq_find(const struct __fbx_sigq *q, int whose) {
	struct pthread *self = __pthread_self();
	int found = -1;
	for (int n = 0; n < q->count; n++) {
		struct pthread *to = q->ent[(q->head + n) % __FBX_SIGQ_DEPTH].to;
		if (whose == FBX_SIGQ_ALL || (to == self && to && (whose & FBX_SIGQ_THREAD)))
			return n;
		if (!to && (whose & FBX_SIGQ_PROCESS)) {
			if (!(whose & FBX_SIGQ_THREAD)) return n;
			if (found < 0) found = n;
		}
	}
	return found;
}

/* Close the gap that a record taken at place `n` leaves. With the lock. */
static void __fbx_sigq_remove(struct __fbx_sigq *q, int n) {
	for (; n > 0; n--)
		q->ent[(q->head + n) % __FBX_SIGQ_DEPTH] = q->ent[(q->head + n - 1) % __FBX_SIGQ_DEPTH];
	q->head = (q->head + 1) % __FBX_SIGQ_DEPTH;
	q->count--;
}

int __fbx_rtsigq_count(int sig);

hidden int __fbx_sigq_left(int sig, int whose) {
	if (!__fbx_rtsigq_count(sig)) return 0;
	/* A vfork child's set is one. */
	if (__fbx_vfork_pend) return 1;
	struct __fbx_sigq *q = &__fbx_rtsigq[sig - __FBX_RTSIG_MIN];
	unsigned long mask[_NSIG/(8*sizeof(long))];
	__fbx_sigq_lock(q, mask);
	int n = __fbx_sigq_find(q, whose);
	__fbx_sigq_unlock(q, mask);
	return n >= 0;
}

hidden void __fbx_sigq_drop_thread(struct pthread *t) {
	for (int i = 0; i < __FBX_RTSIG_N; i++) {
		struct __fbx_sigq *q = &__fbx_rtsigq[i];
		if (!__atomic_load_n(&q->count, __ATOMIC_ACQUIRE)) continue;
		unsigned long mask[_NSIG/(8*sizeof(long))];
		__fbx_sigq_lock(q, mask);
		for (int n = 0; n < q->count; )
			if (q->ent[(q->head + n) % __FBX_SIGQ_DEPTH].to == t) __fbx_sigq_remove(q, n);
			else n++;
		__fbx_sigq_unlock(q, mask);
	}
}

hidden int __fbx_sigq_take(int sig, siginfo_t *si, int whose) {
	if (!si) return 0;
	struct __fbx_sigq_ent e;
	int got = 0;
	if (__fbx_sig_is_std(sig)) {
		got = __fbx_stdsigq_take(sig, &e);
	} else if (__fbx_sig_is_rt(sig) && __fbx_vfork_pend) {
		struct __fbx_vfork_pend *vp = __fbx_vfork_pend;
		for (int i = 0; i < vp->rt_count; i++) {
			if (vp->rt[i].sig != sig) continue;
			e = vp->rt[i].ent;
			vp->rt_count--;
			for (; i < vp->rt_count; i++) vp->rt[i] = vp->rt[i + 1];
			got = 1;
			break;
		}
	} else if (__fbx_sig_is_rt(sig)) {
		struct __fbx_sigq *q = &__fbx_rtsigq[sig - __FBX_RTSIG_MIN];
		unsigned long mask[_NSIG/(8*sizeof(long))];
		__fbx_sigq_lock(q, mask);
		int n = __fbx_sigq_find(q, whose);
		if (n >= 0) {
			e = q->ent[(q->head + n) % __FBX_SIGQ_DEPTH];
			__fbx_sigq_remove(q, n);
			got = 1;
		}
		__fbx_sigq_unlock(q, mask);
	}
	if (!got) return 0;
	memset(si, 0, sizeof *si);
	si->si_signo = sig;
	si->si_code  = e.code;
	si->si_value = e.value;
	if (e.code == SI_TIMER) {
		si->si_timerid = e.timer;
		si->si_overrun = 0;
	} else {
		si->si_pid   = e.pid;
		si->si_uid   = e.uid;
	}
	return e.to ? FBX_SIGQ_THREAD : FBX_SIGQ_PROCESS;
}

/* Live queued-record count for RT signal `sig` (0 for a non-RT signal), for the
 * process and all its threads. */
int __fbx_rtsigq_count(int sig) {
	if (!__fbx_sig_is_rt(sig)) return 0;
	struct __fbx_vfork_pend *vp = __fbx_vfork_pend;
	if (vp) {
		int n = 0;
		for (int i = 0; i < vp->rt_count; i++) n += vp->rt[i].sig == sig;
		return n;
	}
	/* One aligned word, so no lock: fork(), waitpid() and every drain ask this
	 * for all realtime signals. */
	return __atomic_load_n(&__fbx_rtsigq[sig - __FBX_RTSIG_MIN].count, __ATOMIC_ACQUIRE);
}

/* firebox#WP1, firebox#A70: fbx_host_note.h. */
static void __fbx_note_leave(struct __fbx_host_note *n)
{
	struct pthread *self = __pthread_self();
	n->magic = FBX_HOST_NOTE_MAGIC;
	n->outer = self->result;
	self->result = n;
}

hidden void __fbx_note_done(struct __fbx_host_note *n)
{
	__pthread_self()->result = n->outer;
}

/* For fork: what the program blocks. The mask in memory has every signal by then. */
hidden void __fbx_note_mask(struct __fbx_host_note *n, const sigset_t *set)
{
	n->what = FBX_NOTE_MASK;
	memcpy(n->mask, set, sizeof n->mask);
	__fbx_note_leave(n);
}

/* For exec: where what is pending for this thread and its process is described.
 * Nothing is taken: the exec may fail. The host passes it on, nobody else does.
 * A POSIX timer's signal goes with the timer, as on Linux. */
hidden void __fbx_note_timers(struct __fbx_host_note *) __attribute__((__weak__));
hidden void __fbx_note_pending(struct __fbx_host_note *n)
{
	struct __fbx_vfork_pend *vp = __fbx_vfork_pend;
	memset(n, 0, sizeof *n);
	n->what = FBX_NOTE_PENDING | FBX_NOTE_TARGET;
	n->self = (uintptr_t)__pthread_self();
	n->ent_to = offsetof(struct __fbx_sigq_ent, to);
	n->ent_size = sizeof(struct __fbx_sigq_ent);
	if (vp) {
		n->own_set = (uintptr_t)vp->words;
		n->std = (uintptr_t)vp->std;
		n->std_stride = sizeof *vp->std;
		n->std_full = (uintptr_t)&vp->std_full;
		n->list = (uintptr_t)vp->rt;
		n->list_count = (uintptr_t)&vp->rt_count;
		n->list_stride = sizeof *vp->rt;
		n->list_ent = (uintptr_t)&vp->rt->ent - (uintptr_t)vp->rt;
	} else {
		n->std = (uintptr_t)&__fbx_stdsigq->ent;
		n->std_stride = n->std_full_stride = sizeof *__fbx_stdsigq;
		n->std_full = (uintptr_t)&__fbx_stdsigq->full;
		n->rt = (uintptr_t)__fbx_rtsigq->ent;
		n->rt_head = (uintptr_t)&__fbx_rtsigq->head;
		n->rt_count = (uintptr_t)&__fbx_rtsigq->count;
		n->rt_first = __FBX_RTSIG_MIN;
		n->rt_signals = __FBX_RTSIG_N;
		n->rt_stride = sizeof *__fbx_rtsigq;
		n->rt_depth = __FBX_SIGQ_DEPTH;
		if (__fbx_note_timers) __fbx_note_timers(n);
	}
	__fbx_note_leave(n);
}

/* firebox#47K -- which thread a libc signal call names inside a vfork window.
 *
 * The child runs on the vforking thread's struct pthread, whose `tid` is the
 * PARENT thread's. Two kinds of caller read it, and they mean different
 * threads (MEASURED on Alpine abbc135a7d39, vfk.c):
 *
 *   - a delivery the kernel would make to the CALLER: a pending signal's
 *     default action handed to the host when it is unblocked, an unblocked
 *     sigqueue(getpid()), or the notification of a message queue the caller
 *     registered on itself, taken by the sending thread.
 *     That is the child (`pend-unblock`: the child dies of its own SIGTERM,
 *     the parent lives). These ask __fbx_self_delivery_tid(), the child's
 *     own host thread.
 *   - a delivery the kernel would make to ANOTHER PROCESS whose state is in
 *     this memory: the notification of a message queue the parent registered
 *     on, when the child sends (`mq-notify`: the parent's handler, SI_MESGQ,
 *     si_pid the child). The in-guest queues are the only such state;
 *     __fbx_vfork_notify_lender() below.
 *   - musl's tkill(self->tid): raise(), pthread_kill(pthread_self()),
 *     abort(). Linux's tids are global and this one is the parent thread's,
 *     so the signal is the PARENT's, with the child as its sender
 *     (`rt-raise`: the parent's handler runs once, SI_TKILL, si_pid the
 *     child). The parent thread is suspended in vfork() and takes it when it
 *     resumes, so no host call is involved: __fbx_vfork_tkill_lender() pends
 *     it in the parent's own tables and the parent thread's own words, and
 *     __fbx_sig_vfork_close drains them once the parent's mask is back.
 *
 * The host is not asked to tell the two apart: it sees a tid in both.
 */
hidden __wasi_tid_t __fbx_self_delivery_tid(void)
{
	struct pthread *self = __pthread_self();
	struct __fbx_vfork_pend *vp = __fbx_vfork_pend;
	if (!vp) return (__wasi_tid_t)self->tid;
	if (!vp->own_tid) {
		__wasi_tid_t tid = 0;
		if (__wasi_thread_id(&tid) != 0) return (__wasi_tid_t)self->tid;
		vp->own_tid = tid;
	}
	return vp->own_tid;
}

/* A record for one of the PARENT's threads goes to the parent's tables: the
 * window is shut for the push. No host call may be made while it is, or a
 * signal could be delivered to the child against the parent's set. */
hidden void *__fbx_vfork_window_shut(void)
{
	void *window = __fbx_vfork_pend;
	__fbx_vfork_pend = 0;
	return window;
}

hidden void __fbx_vfork_window_open(void *window)
{
	__fbx_vfork_pend = window;
}

/* Returns 0 outside a window (the caller sends as it always did). Inside
 * one: `sig` is pending for the thread this child borrowed, and 1. */
hidden int __fbx_vfork_tkill_lender(int sig)
{
	struct __fbx_vfork_pend *vp = __fbx_vfork_pend;
	if (!vp) return 0;
	if (sig <= 0 || sig >= _NSIG) return 1;
	struct pthread *self = __pthread_self();
	pid_t pid = getpid();
	uid_t uid = getuid();
	union sigval none;
	memset(&none, 0, sizeof none);
	/* Realtime instances queue; a full queue coalesces, as for any tkill. */
	void *window = __fbx_vfork_window_shut();
	(void)__fbx_sigq_push(self, sig, none, SI_TKILL, pid, uid, 0);
	__fbx_vfork_window_open(window);
	a_or((volatile int *)&self->pending_sigs[(sig - 1) / 32], 1 << ((sig - 1) % 32));
	return 1;
}

/* A process-directed signal with a record, from a vfork child to `registrant`,
 * a process it borrows its memory from. Returns 0 when the caller is not
 * inside a window or is itself `registrant` (it delivers to itself as it
 * always did); 1 when the signal was sent or, the queue being full, dropped
 * as Linux drops it.
 *
 * The record goes to the parent's tables with the window shut. Who takes the
 * signal is any thread of the parent's that does not block it:
 *
 *   - the thread this child borrowed, when its own mask (the one it had at
 *     vfork(), which the bracket holds) leaves the signal open. It is
 *     suspended, so the signal pends in its own words, as a tkill of it
 *     does, and it takes signal and record together when its vfork()
 *     returns. Asking the host instead delivers to that thread as it
 *     resumes, BEFORE the bracket has closed, when the tables it reads are
 *     still the child's: MEASURED, the handler ran in the parent with
 *     SI_USER where Linux reports SI_MESGQ.
 *   - otherwise the host's choice, as for a kill() of the parent: it wakes a
 *     thread waiting for the signal or pends it on the process. Pending it
 *     here, in the parent's process word, would leave a sibling parked in
 *     sigwait asleep.
 *
 * The tables are the root's of a nest of windows, so a registrant in the
 * middle of a nest, itself suspended, would not find the record. Nothing
 * measured does that. */
hidden int __fbx_vfork_notify_lender(pid_t registrant, int sig, union sigval value, int code)
{
	if (!__fbx_vfork_pend) return 0;
	pid_t pid = getpid();
	if (registrant == pid) return 0;
	uid_t uid = getuid();
	struct __fbx_sig_vfork_undo *u = __fbx_sig_undo;
	while (u && u->outer) u = u->outer;
	struct pthread *self = __pthread_self();
	unsigned long bit = 1UL << (sig - 1) % (8 * sizeof(long));
	int here = u && self && !(u->blocked[(sig - 1) / (8 * sizeof(long))] & bit);
	void *window = __fbx_vfork_window_shut();
	int full = __fbx_sigq_push(here ? self : 0, sig, value, code, pid, uid, 0);
	__fbx_vfork_window_open(window);
	if (full) return 1;
	if (here)
		a_or((volatile int *)&self->pending_sigs[(sig - 1) / 32], 1 << ((sig - 1) % 32));
	else
		(void)__wasi_proc_signal((__wasi_pid_t)registrant, (__wasi_signal_t)sig);
	return 1;
}

/* Mark RT signal `sig` pending on the CALLING thread: the PAIRED bit write.
 *
 * One caller: __fbx_sigjmp_unwind_handlers, re-arming the records a longjmp
 * left behind when it abandoned this thread's RT ring drain.
 *
 * firebox#KFC — THIS thread's own set only. It used to write the process-wide
 * word too (#4MP: the old drains cleared that word only as a mirror of the own
 * bits they claimed, so a word-only mark could never be cleared). The word is
 * now the process's own set, claimed directly by every consumer (sigtimedwait,
 * __wasm_drain_pending_pass), so the pair would be TWO pending instances: the
 * thread's and the process's. MEASURED before this (LH2 kwdiag `rt-wait-h`,
 * main blocks SIGRTMIN, a sibling sigwaits, main kill(getpid())): the sibling
 * accepted, main still read it pending; Linux 0.
 *
 * kill(getpid(), RT) no longer calls this: it is process-directed, so the host
 * pends it in the process-wide set when the kill returns. sigtimedwait re-arms
 * the set it took the instance from (sigtimedwait.c __sigtw_repend). */
void __fbx_rtsig_repend(int sig) {
	struct pthread *self = __pthread_self();
	int word = (sig - 1) / 32;
	int bit  = 1 << ((sig - 1) % 32);
	if (self) a_or(__fbx_thread_pending(self, word), bit);
}

/* firebox#VYD — is a real USER handler installed for `sig` (as opposed to
 * SIG_DFL or SIG_IGN)? __fbx_handler_set records the bit ONLY for a real
 * handler (see __libc_sigaction: `sa_handler != SIG_DFL && != SIG_IGN`), so
 * this is the exact discriminator __wasm_raise_self needs to decide whether an
 * unblocked self-raise can be delivered synchronously in-guest (a handler runs)
 * versus routed to the host (which owns the SIG_DFL terminate/core/ignore
 * default + parent waitpid encoding). */
static inline int __fbx_handler_installed(int sig) {
	if (sig < 1 || sig >= _NSIG) return 0;
	return (__fbx_handler_set[(sig-1)/(8*sizeof(long))]
	        >> ((sig-1)%(8*sizeof(long)))) & 1UL;
}

/* firebox#VYD — clear ALL queued/pending signal state for the CALLING thread's
 * process. POSIX fork(2): "the child process shall have ... the set of signals
 * pending for the child process is cleared." Called from _Fork's child branch
 * (the child inherits a COPY of the parent's linear memory, so without this the
 * child's __fbx_rtsigq ring keeps the parent's queued RT records). This is both
 * the faithful "child pending set is empty" AND the fix that prevents the
 * async-fork-in-handler explosion regression/raise-race pins: handler1 fork()s
 * from INSIDE the RT ring-drain loop, so a child that inherited a non-empty ring
 * would re-enter the drain loop and fork grandchildren unboundedly. Clearing
 * here makes the child's `while(__fbx_rtsigq_pop_si(...))` re-check see an empty
 * ring and exit cleanly. Runs on the calling (sole surviving) thread only; the
 * host gives the child a fresh empty per-thread signal queue (proc_fork), so
 * this reconciles the guest depth store with the host's fresh state. */
void __fbx_clear_pending_on_fork(void) {
	/* Clear every per-signal RT ring. Reset lock words too — the child is
	 * single-threaded at this point, so any lock held by a now-gone sibling
	 * (or by this thread mid-op at the fork snapshot) must not wedge it. */
	for (int i = 0; i < __FBX_RTSIG_N; i++) {
		__fbx_rtsigq[i].lock[0] = 0;
		__fbx_rtsigq[i].head = 0;
		__fbx_rtsigq[i].count = 0;
	}
	/* firebox#SGV — and every standard signal's pending record. */
	for (int i = 0; i < 32; i++) {
		__fbx_stdsigq[i].lock[0] = 0;
		__fbx_stdsigq[i].full = 0;
	}
	/* Clear the process-wide + this-thread pending bitmasks. */
	for (int w = 0; w < __WASM_PENDING_WORDS; w++) {
		__wasm_pending_sigs[w] = 0;
	}
	struct pthread *self = __pthread_self();
	if (self) {
		for (int w = 0; w < ((_NSIG + 31) / 32); w++) {
			self->pending_sigs[w] = 0;
		}
	}
}

/* firebox#EMN — cross-process sigqueue si_value pull.
 *
 * A `sigqueue(pid, sig, value)` targeting ANOTHER process cannot deliver the
 * `si_value` through the machinery above: the forked receiver holds a SEPARATE
 * linear memory (so the sender's `__fbx_rtsigq` self-ring is unreachable), and
 * the WASI `proc_signal` seam is `(pid, signal)` only. The value round-trips
 * through the HOST instead — the sender routes an RT cross-process sigqueue
 * through `proc_signal_info` (sigqueue.c), the host stashes the payload on the
 * target process, and this helper (called from `__wasm_signal`'s SA_SIGINFO
 * delivery when the local self-ring is empty) pulls it back via `signal_info_get`.
 * Returns 1 and fills *si on a hit; 0 when the host has no queued cross-process
 * value for `sig` (a bare kill()/raise()), so the caller builds the SI_USER
 * default.
 *
 * Inv 8: `signal_info_get`/`proc_signal_info` are ADDITIVE WASIX imports — a
 * deliberate, recorded divergence, needed only because faithful cross-process
 * sigqueue payload delivery has no home in the (pid, signal) seam. A guest that
 * never sigqueues cross-process never emits them. */
#if defined(__wasm64__)
#define __FBX_WASIX_MODULE "wasix_64v1"
#else
#define __FBX_WASIX_MODULE "wasix_32v1"
#endif

extern int32_t __imported_fbx_signal_info_get_full(int32_t sig, uint64_t *value,
                                                   uint32_t *pid, uint32_t *uid,
                                                   int32_t *code, uint32_t *pending)
	__attribute__((__import_module__(__FBX_WASIX_MODULE),
	               __import_name__("signal_info_get_full")));

/* 0: the host has no record of `sig`. Else one was taken: 1 when it was the
 * last, 2 when more are left, 3 when more are left and the host has marked the
 * signal pending for them (firebox#9FX). An older host doesn't say 3. */
__attribute__((__visibility__("hidden")))
int __fbx_signal_info_fill_si(int sig, siginfo_t *si)
{
	uint64_t value;
	uint32_t pid, uid, pending;
	int32_t code;
	if (__imported_fbx_signal_info_get_full(sig, &value, &pid, &uid, &code, &pending))
		return 0;
	int left = pending & 2 ? 3 : pending ? 2 : 1;
	if (!si) return left;
	memset(si, 0, sizeof *si);
	si->si_signo = sig;
	si->si_code = code;
	memcpy(&si->si_value, &value, sizeof si->si_value);
	si->si_pid = (pid_t)pid;
	si->si_uid = (uid_t)uid;
	return left;
}
#endif

void __get_handler_set(sigset_t *set)
{
	memcpy(set, __fbx_handler_set, _NSIG/8);
}

_Noreturn
static void core_handler(int sig) {
    /* firebox#R3M — declare WHICH default action is killing this process,
     * before the abort() that manufactures the 127. First-wins, so an abort()
     * that terminate_handler already attributed to its own signal is not
     * relabelled SIGABRT here. See __fbx_terminating_sig. */
    __fbx_note_terminating(sig);
    /* firebox#6DB — silent; see the note above terminate_handler. */
    abort();
}

/* firebox#AQH — SIGNAL_UNKILLABLE for the SIG_DFL "terminate" default action.
 *
 * WHEN THIS FUNCTION RUNS AT ALL. Only when the host could not PROVE our
 * disposition. The host applies the default action itself whenever it can read
 * the `__fbx_handler_set` mirror (wasmer `env.rs::first_no_handler_default_
 * terminate`); an unprovable disposition returns `None` there and is
 * deliberately LEFT ALONE, because reading "unknown" as "no handler" would
 * convert an absence into a kill. The signal then falls through to the
 * cooperative `__wasm_signal` dispatch, which lands here — and at this point
 * the guest is the only party that still knows the disposition is SIG_DFL.
 *
 * THE DEFECT, MEASURED 2026-08-05. Arm A3 vs A4 of #AQH's in-process harness:
 * the same guest (no handler, blocks forever), the same sysroot, the same link,
 * with the seven disposition exports stripped from an otherwise BYTE-IDENTICAL
 * module — so exactly one axis varies. Signal delivered through the shipped
 * `StopHandle` channel; the known-positive (identical guest WITH a handler)
 * exits 77 on both postures, so delivery is proven on the noexport posture too
 * and A3's outcome is a real measurement rather than a dead channel.
 *
 *   A4  exports present  ->  ForceKilled / 137   pid 1 SURVIVED the SIGTERM
 *   A3  exports absent   ->  ExitedOnSignal / 127 + a stderr line   pid 1 DIED
 *
 * Reproduced through the real CLI, `firebox run <prog>` on the same 2x2:
 * noexport pid-1 gave rc=127 and `Program recieved termination signal:
 * Terminated`, where the export arm survived to its own `_exit(66)`.
 *
 * pid 1 is `SIGNAL_UNKILLABLE`: the kernel drops a SIG_DFL fatal-default signal
 * aimed at the namespace child-reaper before delivery ("Attempted to kill
 * init!"), and only an out-of-namespace FORCED kill breaks through. The host
 * encodes exactly that rule (`WasiProcess::reaper_suppresses_default_signal`)
 * and A4 shows it working. Losing the rule because a SYMBOL was unreadable is
 * invariant 4's silent divergence, between two artifacts of the same program.
 *
 * WHY `getpid() == 1` IS THE RULE HERE AND NOT A LOOKALIKE. #AQH's own C5
 * correction objected that the guest cannot see namespace child-reaper
 * identity or force/ancestor origin, so a guest-side pid test would implement
 * a lookalike. Checked, and it holds on this substrate:
 *   - IDENTITY: the host stamps `SIGNAL_UNKILLABLE` at `pid == 1` and only
 *     there (`control_plane.rs::new_process`, never inherited by a fork child)
 *     — the same test, on the same numbering the guest reads back. Under
 *     `firebox run --init` the injected tini is pid 1 and the user program is
 *     pid 2, and `getpid()` reports 2, so the role still tracks. The one
 *     divergence would be a nested `unshare(CLONE_NEWPID)` init, and no
 *     nested-ns syscall exists yet (process.rs, the 3T8 (c) test says so).
 *   - FORCE: an ancestor `firebox stop`/`kill` does not come through here at
 *     all — `force_terminate_from_ancestor` flips the finished-status atomic
 *     directly. MEASURED: with this fix in place A3 reaps as ForceKilled/137,
 *     so ignoring here does NOT make pid 1 unstoppable.
 *   - DISPOSITION: this function is reached only for SIG_DFL by construction,
 *     which is the very fact the host was missing.
 *
 * THE pid >= 2 ARM AND ITS STATUS — still load-bearing, still measured.
 * MEASURED 2026-07-30 on this task (`reports/witness-aqh/`, 20/20): at pid >= 2
 * a fork child raising with SIG_DFL is observed by its parent as
 * `WIFSIGNALED=1, WTERMSIG == the signal raised` — FAITHFUL, in both export
 * postures. Replacing this function's `abort()` with a "faithful"
 * `_Exit(128 + sig)` would still be a REGRESSION: the number would match but
 * the process would become `WIFEXITED`, where the measurement says a parent
 * sees `WIFSIGNALED`. So the `abort()` stays.
 *
 * ⚠️ SUPERSEDED, and deliberately replaced rather than appended (firebox#6DB,
 * 2026-09-01): this block used to say the pid >= 2 arm was frozen BYTE FOR
 * BYTE because deleting the `fprintf` would move the `abort()` earlier inside
 * an UNATTRIBUTED race. The `fprintf` is now gone and the objection is
 * RETIRED, on evidence rather than on argument — see the firebox#6DB note
 * below for the 400-run A/B that bounds it. The attribution is also no longer
 * open on this artifact: the status is manufactured by
 * `__fbx_note_terminating()` (firebox#R3M) plus `abort()`'s `_Exit(127)`, and
 * both are unmoved by the deletion.
 *
 * WHY NOT `__wasi_proc_raise(sig)` — the "hand the signal back to the host"
 * shape an earlier #AQH design proposed, guarded by a one-shot latch. It is
 * provably useless, not merely risky: this function is reached ONLY on the
 * declining-probe posture, so a raise re-enters the same drain, declines
 * again, and dispatches straight back here. The latch would fire on the first
 * re-entry every single time and fall through to whatever follows it — so the
 * design buys nothing over doing that thing directly. On the posture where the
 * host CAN claim the signal, this function is never reached at all.
 */
/* firebox#6DB — THE DEFAULT ACTION IS SILENT, because the Linux kernel's is.
 *
 * Upstream wasix-libc announced each SIG_DFL default action on stderr
 * ("Program recieved <kind> signal: %s", sic). Linux prints NOTHING from libc
 * or from the kernel when a process is terminated, cored or stopped by a
 * default action — the shell that reaps it may say "Terminated", but the dying
 * process emits no bytes. A guest that prints here writes a line into the
 * program's own stderr that the same program on Linux does not, which is
 * invariant 0's "no user-visible Firebox-specific knowledge, ever". The
 * misspelling made it unmistakably ours, and it has already been read as
 * evidence by an unrelated investigation (#584's "decisive line").
 *
 * ⛔ THIS IS NOT THE #AQH/#NRW MISSING-EXPORT HOLE AND DELETING THE PRINT DOES
 * NOT DEPEND ON IT. These handlers are ALSO the correct actor on a path that
 * exists whatever the artifact exports: a SYNCHRONOUS IN-GUEST SELF-RAISE
 * (raise(), an SA_RESETHAND re-raise, kill(getpid(),...)) is dispatched
 * straight into __wasm_signal without the host being asked, exactly as Linux
 * performs a self-raise's default action in-kernel. So the print is not a
 * symptom of an unreadable disposition mirror that a fleet relink retires —
 * it is an unconditional divergence on a permanently-live path, and the fix
 * belongs to the polyfill itself.
 *
 * ON #AQH's C1 OBJECTION (deleting the fprintf moves the abort() earlier,
 * inside an unattributed race that currently lands right): MEASURED
 * 2026-09-01, 400 runs — 40 per arm across 5 arms on 2 twins of the #R3M
 * witness differing on this axis ALONE (3 announcement strings present vs 0,
 * same sysroot, same link line). Every arm collapsed to a SINGLE status value,
 * identical between the twins, 0 variance; the only difference measured was
 * stderr itself (40/40 non-empty on the print twin's `resethand` arm, 0/40 on
 * the no-print twin). The parent still observes WIFSIGNALED=1 WTERMSIG=15 on
 * `resethand`, the one arm that reaches this function. The status is supplied by __fbx_note_terminating() +
 * abort()'s _Exit(127), both of which are UNMOVED; the fprintf was never
 * load-bearing for it. Witness: the 6DB task dir's witness recipe. */
static void terminate_handler(int sig) {
    /* Re-read the pid rather than caching it: `fork()` changes it, and a
     * cached 1 in a child would make an ordinary process unkillable. */
    if (getpid() == 1)
        return;
    /* firebox#R3M — declare WHICH default action is killing this process.
     * Placed AFTER the pid-1 return so an unkillable init never claims a
     * termination it survived, and BEFORE the abort() that manufactures the
     * 127, so the signal is recorded even if this store is all that runs.
     * (It used to be described as "before the fprintf"; firebox#6DB deleted
     * that fprintf, so the a_cas is now the whole body.) */
    __fbx_note_terminating(sig);
    abort();
}

_Noreturn
static void stop_handler(int sig) {
    /* firebox#6DB — silent; see the note above terminate_handler. */
    (void)sig;
    abort();
}

static void continue_handler(int sig) {
    // do nothing
}

#ifdef __wasilibc_unmodified_upstream
typedef void (*sighandler_t)(int);
static const sighandler_t default_handlers[_NSIG] = {
    // Default behavior: "core".
    [SIGABRT] = core_handler,
    [SIGBUS] = core_handler,
    [SIGFPE] = core_handler,
    [SIGILL] = core_handler,
#if SIGIOT != SIGABRT
    [SIGIOT] = core_handler,
#endif
    [SIGQUIT] = core_handler,
    [SIGSEGV] = core_handler,
    [SIGSYS] = core_handler,
    [SIGTRAP] = core_handler,
    [SIGXCPU] = core_handler,
    [SIGXFSZ] = core_handler,
#if defined(SIGUNUSED) && SIGUNUSED != SIGSYS
    [SIGUNUSED] = core_handler,
#endif

    // Default behavior: ignore.
    [SIGCHLD] = SIG_IGN,
#if defined(SIGCLD) && SIGCLD != SIGCHLD
    [SIGCLD] = SIG_IGN,
#endif
    [SIGURG] = SIG_IGN,
    [SIGWINCH] = SIG_IGN,

    // Default behavior: "continue".
    [SIGCONT] = continue_handler,

    // Default behavior: "stop".
    [SIGSTOP] = stop_handler,
    [SIGTSTP] = stop_handler,
    [SIGTTIN] = stop_handler,
    [SIGTTOU] = stop_handler,

    // Default behavior: "terminate".
    [SIGHUP] = terminate_handler,
    [SIGINT] = terminate_handler,
    [SIGKILL] = terminate_handler,
    [SIGUSR1] = terminate_handler,
    [SIGUSR2] = terminate_handler,
    [SIGPIPE] = terminate_handler,
    [SIGALRM] = terminate_handler,
    [SIGTERM] = terminate_handler,
    [SIGSTKFLT] = terminate_handler,
    [SIGVTALRM] = terminate_handler,
    [SIGPROF] = terminate_handler,
    [SIGIO] = terminate_handler,
#if SIGPOLL != SIGIO
    [SIGPOLL] = terminate_handler,
#endif
    [SIGPWR] = terminate_handler,
};
#else
typedef void (*sighandler_t)(int);
static sighandler_t default_handler = NULL;

static void __default_handler(int sig) {
	switch (sig) {
		// Default behavior: "core".
		case SIGABRT:
		case SIGBUS:
		case SIGFPE:
		case SIGILL:
	#if SIGIOT != SIGABRT
		case SIGIOT:
	#endif
		case SIGQUIT:
		case SIGSEGV:
		case SIGSYS:
		case SIGTRAP:
		case SIGXCPU:
		case SIGXFSZ:
	#if defined(SIGUNUSED) && SIGUNUSED != SIGSYS
		case SIGUNUSED:
	#endif
			core_handler(sig);
			break;

		// Default behavior: ignore.
		case SIGCHLD:
#if defined(SIGCLD) && SIGCLD != SIGCHLD
		case SIGCLD:
#endif
		case SIGURG:
		case SIGWINCH:
			/* SIG_IGN is the sentinel value (void(*)(int))1, not a
			 * real function. Calling it traps "uninitialized element"
			 * at runtime. POSIX "ignore" default means do nothing. */
			(void)sig;
			break;

		// Default behavior: "continue".
		case SIGCONT:
			continue_handler(sig);
			break;

		// Default behavior: "stop".
		case SIGSTOP:
		case SIGTSTP:
		case SIGTTIN:
		case SIGTTOU:
			stop_handler(sig);
			break;

		// Default behavior: "terminate".
		case SIGHUP:
		case SIGINT:
		case SIGKILL:
		case SIGUSR1:
		case SIGUSR2:
		case SIGPIPE:
		case SIGALRM:
		case SIGTERM:
		case SIGSTKFLT:
		case SIGVTALRM:
		case SIGPROF:
		case SIGIO:
#if SIGPOLL != SIGIO
		case SIGPOLL:
#endif
		case SIGPWR:
			terminate_handler(sig);
			break;

		/* firebox#6Q5 — Default behavior for a REALTIME signal: "terminate".
		 *
		 * signal(7): every signal in SIGRTMIN..SIGRTMAX has default action
		 * Term. There is no RT signal whose default is Ign, so before this arm
		 * existed an RT signal at SIG_DFL matched no case, fell out of the
		 * switch, and this function simply RETURNED — the process survived a
		 * signal Linux kills it with, indistinguishable from a signal never
		 * sent. Invariant 0's false-success branch; a lost signal, not a wrong
		 * status.
		 *
		 * ⛔ `case SIGRTMIN ... SIGRTMAX:` DOES NOT COMPILE: <signal.h> defines
		 * both as calls to __libc_current_sigrtmin()/__libc_current_sigrtmax(),
		 * which are not constant expressions. Use the same __FBX_RTSIG_MIN /
		 * __FBX_RTSIG_MAX pair and __fbx_sig_is_rt() predicate that the #VYD RT
		 * queue above already keys on, so the two never drift apart.
		 *
		 * ⛔ This arm is deliberately NOT a blanket `default: terminate_handler`,
		 * even though fail-closed is the usual shape for a catch-all. Signals
		 * 32/33/34 are musl-RESERVED (SIGTIMER/SIGCANCEL/SIGSYNCCALL,
		 * src/internal/pthread_impl.h), and under wasix musl installs NO handler
		 * for them — init_cancellation()/cancel_handler() in
		 * src/thread/pthread_cancel.c are both inside
		 * `#ifdef __wasilibc_unmodified_upstream`. pthread_cancel() sends
		 * SIGCANCEL cross-thread purely for its WAKE side effect and relies on
		 * this switch dropping it ("SIGCANCEL itself is dropped by the guest
		 * dispatcher (musl-reserved 33); the wake is the load-bearing effect").
		 * A blanket default: would therefore turn every cross-thread
		 * pthread_cancel() into process termination. Terminating exactly
		 * 35..64 leaves the three reserved numbers on their existing path.
		 *
		 * Routing through terminate_handler() inherits its #AQH getpid()==1
		 * return (SIGNAL_UNKILLABLE for init) and its #R3M
		 * __fbx_note_terminating(sig) attribution, which is what lets the host
		 * report WIFSIGNALED/WTERMSIG==signo instead of the abort() 127. */
		default:
			if (__fbx_sig_is_rt(sig))
				terminate_handler(sig);
			break;
	}
}
#endif

static sighandler_t handlers[_NSIG];

volatile int __eintr_valid_flag;

#ifdef __wasilibc_unmodified_upstream
#else
/* Forward declarations for the internal helpers the dispatcher consults.
 * Defined above / in thread/pthread_sigmask.c. */
extern volatile int __wasm_pending_sigs[];
int __wasm_thread_sig_blocked(int sig);

/* Record a signal as pending on THIS thread. Bit (sig-1) set = pending.
 * Per-thread storage avoids a cross-thread coalescing bug when multiple
 * threads concurrently block/raise — otherwise one thread's UNBLOCK would
 * drain another thread's pending signals and re-raise on the wrong tid. */
static inline void __wasm_pend_signal(int sig) {
	struct pthread *self = __pthread_self();
	if (!self) return;
	int word = (sig - 1) / 32;
	int bit = (sig - 1) % 32;
	a_or(__fbx_thread_pending(self, word), 1 << bit);
	/* firebox#C3E — and ONLY there. This pend belongs to THIS thread: it is a
	 * thread-directed instance (raise, pthread_kill, a timer's directed
	 * expiry, an in-handler or inline-window deferral), the kernel's
	 * `task->pending`. It used to be ORed into the process-wide
	 * __wasm_pending_sigs[] too, which sigpending(2) read, so every thread
	 * reported every other thread's pends, a new thread started with its
	 * creator's (Open POSIX pthread_create/8-1, "SIGUSR1 is member of new
	 * thread pendingset"), and a sibling's sigwait could claim it from the
	 * process arm (the #6D9 leak, closed then for the sigwait arm only). The
	 * process-wide word now carries process-directed instances (the host's
	 * router and kill/sigqueue/timer pends), the kernel's `shared_pending`,
	 * and sigpending(2) reports both sets. MEASURED on Linux (alpine:3.24): a
	 * raise() pend is invisible to a thread created after it; a kill(getpid())
	 * pend is visible to it. */
	/* firebox#43B / S5 — a signal just became PENDING on this thread.
	 * Wake any sigtimedwait/sigwait/sigsuspend waiter parked on this
	 * thread's wake counter so it can claim the newly-pending signal.
	 * sigtimedwait parks on sigsuspend_tick with __timedwait; without this
	 * bump a thread that pends a signal and then waits for it (or a
	 * cross-thread pthread_kill that pends on the TARGET thread, which
	 * runs __wasm_signal on its own stack — sigwait/6-2) would block until
	 * the timeout. The dispatch path (handler ran) bumps this counter at
	 * the bottom of __wasm_signal; the ENQUEUE path (blocked → pended)
	 * returns early before that bump, so it must wake here. */
	a_inc(&self->sigsuspend_tick);
	__wake(&self->sigsuspend_tick, 1, 1);
}

/* firebox#6D9 — pend a signal that is being ACCEPTED by THIS thread's sigwait
 * (it is a member of self->sigwait_set) into the PER-THREAD claim surface
 * ONLY — deliberately NOT into the process-wide __wasm_pending_sigs[].
 *
 * WHY (the sigwait/6-2 double-observe): a thread-directed pthread_kill to a
 * sigwaiting thread is dispatched to that thread's own __wasm_signal, which
 * pends the signal. The plain __wasm_pend_signal ALSO ORs the bit into the
 * process-wide __wasm_pending_sigs[]. That process-wide bit is claimable by
 * the PROCESS-DIRECTED arm of __sigtw_claim (sigtimedwait.c) running on ANY
 * OTHER sigwaiter — so between the target's pend and its own claim-clear, a
 * non-target thread can steal the signal (n_awaken==2 / last_awaken!=target,
 * flipping sigwait/6-2's two asserts). Linux never leaks a thread-directed
 * signal into the process shared-pending queue where a sibling's sigwait can
 * dequeue it (task->pending vs task->signal->shared_pending): this restores
 * that separation. Only the target's per-thread arm can claim it, so exactly
 * one thread — the addressed one — wakes.
 *
 * The process-wide arm of __sigtw_claim remains the single-consumer surface
 * for genuinely PROCESS-directed signals, which are pended into
 * __wasm_pending_sigs by the host diversion (WasiEnv::try_pend_process_directed
 * / pend_signal_processwide) — NOT by this guest per-thread dispatch — so
 * sigwait/6-1 (kill(getpid())) is untouched.
 *
 * Still bumps+wakes sigsuspend_tick (the target's park is on its own tick), so
 * the addressed thread re-scans and claims from its per-thread bitmask. */
static inline void __wasm_pend_signal_selfonly(int sig) {
	struct pthread *self = __pthread_self();
	if (!self) return;
	int word = (sig - 1) / 32;
	int bit = (sig - 1) % 32;
	a_or(__fbx_thread_pending(self, word), 1 << bit);
	a_inc(&self->sigsuspend_tick);
	__wake(&self->sigsuspend_tick, 1, 1);
}

/* firebox signal-mask machinery — apply a handler's sa_mask (plus the
 * handled signal itself unless SA_NODEFER) to the calling thread's
 * blocked_sigmask for the duration of the handler call, then restore.
 *
 * POSIX: while a signal-catching function runs, the signals in the
 * action's sa_mask, AND (unless SA_NODEFER) the signal being handled,
 * are added to the thread's signal mask; on return the mask is restored
 * to its value at handler entry. Without this, a signal raised inside
 * the handler that the handler explicitly blocked via sa_mask is
 * delivered/handled immediately instead of being held pending — which
 * is exactly what made sigpending() report an empty set inside a
 * handler (Open POSIX sigpending/1-2, 1-3): the raised-and-supposed-to-
 * be-blocked signals never reached __wasm_pending_sigs because
 * __wasm_thread_sig_blocked() saw them unblocked.
 *
 * `saved` receives the thread's blocked_sigmask snapshot so the caller
 * can restore it after the handler returns. Width-agnostic: operates on
 * the unsigned-long words of blocked_sigmask (same layout as sigset_t /
 * k_sigaction.mask). */
static inline void __wasm_apply_handler_mask(const struct k_sigaction *ksa,
                                             int sig, int nodefer,
                                             unsigned long *saved) {
	struct pthread *self = __pthread_self();
	if (!self) return;
	const size_t nwords = _NSIG / (8 * sizeof(long));
	/* ksa->mask is k_sigaction's mask field — a byte array of _NSIG/8
	 * bytes mirroring sigset_t's bit (sig-1) layout. Read it as
	 * unsigned-long words to OR into blocked_sigmask. */
	const unsigned long *add = (const unsigned long *)(const void *)&ksa->mask;
	/* firebox#H2F — SIGKILL and SIGSTOP can never be blocked, including via a
	 * handler's sa_mask (POSIX sigaction: "If sa_mask names SIGKILL or
	 * SIGSTOP, those signals shall not be blocked"). Strip those two bits
	 * from the mask we apply to blocked_sigmask, so an in-handler
	 * raise(SIGKILL)/raise(SIGSTOP) is NOT pended in-guest but routed to the
	 * host, which terminates/stops the process (Open POSIX sigaction/4-*). */
	const size_t kw = (size_t)(SIGKILL - 1) / (8 * sizeof(long));
	const unsigned long kb = 1UL << ((SIGKILL - 1) % (8 * sizeof(long)));
	const size_t sw = (size_t)(SIGSTOP - 1) / (8 * sizeof(long));
	const unsigned long sb = 1UL << ((SIGSTOP - 1) % (8 * sizeof(long)));
	for (size_t i = 0; i < nwords; i++) {
		unsigned long a = add[i];
		if (i == kw) a &= ~kb;
		if (i == sw) a &= ~sb;
		saved[i] = self->blocked_sigmask[i];
		self->blocked_sigmask[i] |= a;
	}
	/* Unless SA_NODEFER, the handled signal is also blocked for the
	 * handler's duration (the default: a second instance of the same
	 * signal is held pending, not re-entered). */
	if (!nodefer && sig >= 1 && sig < _NSIG) {
		size_t w = (size_t)(sig - 1) / (8 * sizeof(long));
		unsigned long b = 1UL << ((sig - 1) % (8 * sizeof(long)));
		self->blocked_sigmask[w] |= b;
	}
}

/* Restore the thread's blocked_sigmask to the snapshot taken at handler
 * entry. Mirrors __wasm_apply_handler_mask. */
static inline void __wasm_restore_handler_mask(const unsigned long *saved) {
	struct pthread *self = __pthread_self();
	if (!self) return;
	const size_t nwords = _NSIG / (8 * sizeof(long));
	for (size_t i = 0; i < nwords; i++) {
		self->blocked_sigmask[i] = saved[i];
	}
}

/* How many signal handlers are currently executing on the calling
 * thread (per-thread in_handler_depth). Read by __wasm_raise_self to
 * scope in-guest synchronous self-raise handling to the in-handler
 * window. */
static inline int __wasm_in_any_handler(void) {
	struct pthread *self = __pthread_self();
	return self ? self->in_handler_depth : 0;
}

/* Drain the calling thread's pending bitmask after a mask restore/unblock.
 * User handlers run synchronously in guest code; default actions are handed
 * to the host. Still-blocked signals remain in the pending claim surface. */
/* firebox#QY4 (L2) — claim pending bit `bit` of `word` if it is still set.
 * The compare-and-swap is what lets a drain that a handler's own drain ran
 * inside skip a signal that inner drain already delivered. */
static int __fbx_claim_pending_bit(volatile int *word, int bit) {
	for (;;) {
		int old = *word;
		if (!(old & bit)) return 0;
		if (a_cas(word, old, old & ~bit) == old) return 1;
	}
}

static void __fbx_dispatch_signal(int sig, int host_entry, int from_drain);
static inline void __fbx_note_consumed(int sig, siginfo_t *si);

/* Hand a claimed pending signal to the host for its default action.
 * firebox#SGV — the action consumes this instance; its siginfo record and
 * timer go with it. */
static void __fbx_default_action_by_host(int tid, int sig) {
	__fbx_stdsigq_discard(sig);
	__fbx_note_consumed(sig, NULL);
	(void)__wasi_thread_signal(tid, (__wasi_signal_t)sig);
}

static int __wasm_drain_pending_pass(struct pthread *self) {
	int tid = (int)__fbx_self_delivery_tid();
	int delivered = 0;
	for (int word = 0; word < __WASM_PENDING_WORDS; word++) {
		/* firebox#QY4 (L2) — the bits to raise are the ones pending NOW, each
		 * raised once if deliverable, but each is CLAIMED only as it is
		 * raised. The raise dispatches its handler before it returns, and a
		 * handler may longjmp out of this loop: the bits it has not reached
		 * yet must still be pending then, for the drain that the longjmp's
		 * setjmp runs (__fbx_sigjmp_unwind_handlers). This loop used to swap
		 * the whole word to 0 first, and a jump out of the first handler lost
		 * every signal after it (MEASURED: SIGUSR1 + SIGUSR2 unblocked
		 * together, SIGUSR1's handler siglongjmps: SIGUSR2 never ran). */
		/* firebox#KFC — this thread's own set AND the process's. A
		 * process-directed signal pends once, in __wasm_pending_sigs, until
		 * one thread takes it; the first thread to unblock it is that thread
		 * (POSIX XSH 2.4.1). It used to be pended as a copy in every
		 * blocking thread's own set, and a thread created after the kill had
		 * no copy at all. MEASURED (LH2 kwaith `nonholder`, every thread
		 * blocks, kill(getpid()), a NEW thread sigwaits): main still read it
		 * pending and its unblock ran the handler a second time; Linux 0. */
		int bits = (*__fbx_thread_pending(self, word)) | (*__fbx_process_pending(word));
		while (bits) {
			int bit = a_ctz_32((uint32_t)bits);
			bits &= ~(1 << bit);
			int sig = word * 32 + bit + 1;
			/* A mask restore only releases signals that became deliverable.
			 * Clearing a still-blocked bit and re-enqueuing it through the host
			 * creates a gap where sigpending falsely reports it absent. HXF's
			 * lock-mask restores must leave these signals in the claim surface. */
			if (sig >= _NSIG || __wasm_thread_sig_blocked(sig)) continue;
			if (self->sigwait_set[word] & (1U << bit)) continue;
			if (__wasm_in_handler[sig]) continue;
			/* The thread's own instance first, as Linux dequeues
			 * task->pending before shared_pending. Each set holds its own
			 * instance, so neither claim touches the other set. */
			if (!__fbx_claim_pending_bit(
			        __fbx_thread_pending(self, word), 1 << bit) &&
			    !__fbx_claim_pending_bit(__fbx_process_pending(word), 1 << bit))
				continue;
			if (sig >= 1 && sig < _NSIG) {
				delivered = 1;
				/* User handlers run before the unblocking call returns.
				 * A self-target host nudge is deferred; handing the whole
				 * batch to it would lose the opportunity to prepare nested
				 * frames. Default actions remain owned by the host. */
				if (__fbx_handler_installed(sig)) __fbx_dispatch_signal(sig, 0, 1);
				else {
					__fbx_default_action_by_host(tid, sig);
				}
			}
		}
	}
	return delivered;
}

void __wasm_drain_pending_sigs(void) {
	struct pthread *self = __pthread_self();
	if (!self || __fbx_inline_delivery_depth > 0) return;
	/* A handler dispatched directly by this drain must not recurse into it.
	 * Nested dispatches inside that handler still drain at their own return.
	 * Rescan here after it returns so even an arbitrarily long self-re-raise chain
	 * uses constant dispatch depth. Explicit unblocks inside a handler may
	 * still start a nested drain and deliver synchronously. */
	while (__wasm_drain_pending_pass(self)) {}
}

/* firebox#QY4 — Linux selects pending standard signals by number before RT,
 * but prepares each signal frame (and applies its mask) before entering user
 * code. Another now-deliverable signal prepares a frame above it. Thus empty
 * sa_mask gives reverse handler ENTRY order; blocking the whole set gives
 * ascending entry order. A jump out of an upper frame abandons lower handlers
 * that have not run yet (batch2). Reproduce that with nested guest dispatches,
 * claiming only the bit about to be dispatched so an escaping jump loses no
 * unselected signal. RT depth remains in its ring, consumed by the dispatcher.
 * Exclude this signal: its current ring record has not been consumed yet. */
static void __fbx_stack_pending_handlers(int current)
{
	struct pthread *self = __pthread_self();
	if (!self) return;
	for (int sig = 1; sig < _NSIG; sig++) {
		if (sig == current || sig-32U < 3) continue;
		int word = (sig-1)/32;
		int bit = 1U << ((sig-1)%32);
		if (!(((*__fbx_thread_pending(self, word)) | (*__fbx_process_pending(word))) & bit)) continue;
		if (self->sigwait_set[word] & bit) continue;
		if (__wasm_in_handler[sig] || __wasm_thread_sig_blocked(sig)) continue;
		/* Only user handlers can be staged in guest code. Default actions
		 * (in particular job-control stops) belong to the host drain. */
		if (!__fbx_handler_installed(sig)) continue;
		/* firebox#KFC — own instance first, else the process's; see
		 * __wasm_drain_pending_pass. */
		if (!__fbx_claim_pending_bit(__fbx_thread_pending(self, word), bit) &&
		    !__fbx_claim_pending_bit(__fbx_process_pending(word), bit))
			continue;
		__fbx_dispatch_signal(sig, 0, 0);
	}
}

/* firebox#9PX — SA_ONSTACK alternate-stack delivery.
 *
 * POSIX: a handler installed with SA_ONSTACK, when a valid alternate stack
 * has been registered via sigaltstack(2), executes ON that alternate stack
 * (the canonical use is a SIGSEGV/SIGABRT crash handler that must run when
 * the primary stack is exhausted/corrupt — Go, the Rust backtrace printer,
 * ASan, JVM-likes all rely on it). Linux delivers the handler with the
 * machine stack pointer pointed into the alt region; firebox must match.
 *
 * On wasm there is no machine stack — the C "stack" is the linear-memory
 * shadow stack addressed by the `__stack_pointer` global. To run a handler
 * on the alt stack we point `__stack_pointer` at the top of the registered
 * region for the duration of the handler call, then restore it. The
 * handler's own prologue then carves its frame (and every address-taken
 * local / alloca / __builtin_frame_address) out of the alt region.
 *
 * Mechanism notes / why this is sound:
 *  - The shadow stack grows DOWN, so the live top-of-stack is the HIGHEST
 *    usable address: base ss_sp + ss_size, rounded DOWN to 16 (the wasm C
 *    ABI stack alignment). The callee subtracts from there.
 *  - The swap/restore and the saved-SP value are held in plain locals that
 *    are never address-taken, so the compiler keeps them in wasm locals and
 *    this trampoline needs no shadow-stack frame of its own. The ONLY writes
 *    to `__stack_pointer` here are the two explicit asm stores; nothing else
 *    in the function body touches it. (Verified by wasm-objdump: the only
 *    `global.set __stack_pointer` in __fbx_call_on_altstack_{1,3} are the two
 *    explicit asm stores plus the one that restores the saved value.)
 *  - noinline is load-bearing: inlining back into __wasm_signal would
 *    interleave the swap with __wasm_signal's own frame management (siginfo
 *    is on __wasm_signal's frame) and corrupt it.
 *  - The siginfo_t the SA_SIGINFO handler reads lives on __wasm_signal's
 *    (primary-stack) frame and is passed by pointer; only the handler's OWN
 *    locals move to the alt stack — exactly the Linux contract (siginfo is
 *    in the kernel-built frame; handler locals are on the altstack).
 *  - __fbx_altstack_depth (the per-thread TLS depth, see firebox_altstack.h)
 *    is bumped across the call by the caller so a reentrant sigaltstack(2)
 *    reports SS_ONSTACK and refuses to swap the stack out from under a running
 *    handler (EPERM), and a nested SA_ONSTACK delivery does NOT re-switch
 *    (POSIX: don't recurse onto the same alt stack — keep running on it).
 */
#if defined(__wasm64__)
#define __FBX_SP_GLOBALTYPE ".globaltype __stack_pointer, i64\n"
#else
#define __FBX_SP_GLOBALTYPE ".globaltype __stack_pointer, i32\n"
#endif

/* Compute the alt-stack top (highest usable addr, 16-aligned down). */
static inline uintptr_t __fbx_altstack_top(void) {
	uintptr_t base = (uintptr_t)__fbx_altstack_sp;
	uintptr_t top = base + __fbx_altstack_size;
	return top & ~(uintptr_t)15;
}

__attribute__((noinline))
static void __fbx_call_on_altstack_1(void (*handler)(int), int sig,
                                     uintptr_t alt_top) {
	uintptr_t saved_sp;
	/* saved_sp = __stack_pointer */
	__asm__ volatile(__FBX_SP_GLOBALTYPE
		"global.get __stack_pointer\n"
		"local.set %0\n"
		: "=r"(saved_sp));
	/* __stack_pointer = alt_top */
	__asm__ volatile(__FBX_SP_GLOBALTYPE
		"local.get %0\n"
		"global.set __stack_pointer\n"
		:
		: "r"(alt_top));
	handler(sig);
	/* __stack_pointer = saved_sp */
	__asm__ volatile(__FBX_SP_GLOBALTYPE
		"local.get %0\n"
		"global.set __stack_pointer\n"
		:
		: "r"(saved_sp));
}

/* True iff the active disposition wants on-altstack delivery AND a usable
 * alt stack is registered AND we are not already executing on it. */
static inline int __fbx_should_use_altstack(const struct k_sigaction *ksa) {
	return (ksa->flags & SA_ONSTACK)
		&& __fbx_altstack_sp != 0
		&& __fbx_altstack_size >= MINSIGSTKSZ
		&& __fbx_altstack_depth == 0;
}

static inline void __fbx_prepare_pending_frame(int sig, int on_alt,
	uintptr_t alt_top, sighandler_t handler)
{
	if (handler == SIG_IGN) return;
	/* A prepared SA_ONSTACK frame already owns the alt stack. Pending
	 * frames above it must be prepared there too. Call only AFTER claiming
	 * this frame's RT record: a fork in a nested handler clears queued
	 * signals in the child, but must retain this already-selected frame. */
	if (on_alt)
		__fbx_call_on_altstack_1(__fbx_stack_pending_handlers, sig, alt_top);
	else
		__fbx_stack_pending_handlers(sig);
}

/* firebox#SGV — CALL A HANDLER WITH THE TYPE IT WAS DEFINED WITH.
 *
 * C programs routinely install a handler whose type does not match sa_flags:
 * `sa.sa_handler = h1; sa.sa_flags = SA_SIGINFO;` with `void h1(int)` (Open
 * POSIX aio_suspend/4-1), a `void h(void)` cast into sa_sigaction, a 2-arg
 * `void h(int, siginfo_t *)`. On Linux the call works: the extra arguments sit
 * in registers the callee never reads. MEASURED on alpine:3.24 and
 * debian:trixie, all three run (SGV probe sigshape, arms A, C, F). On wasm,
 * call_indirect checks the callee's exact type, so the 3-arg call made for
 * SA_SIGINFO trapped "indirect call type mismatch" before the handler ran
 * (rc 129 at both widths).
 *
 * wasm cannot ask a funcref its type, but the host can: WASIX's
 * reflect_signature import (used by libffi closures; every Firebox host has
 * it). sigaction() asks once at install time and records which of these four
 * shapes the handler has. The dispatcher then calls it that way. Anything
 * else, or a host whose answer fails the calibration below, keeps the
 * convention sa_flags declares, which is the old behaviour. */
enum {
	__FBX_SHAPE_DECLARED = 0,    /* call as sa_flags says */
	__FBX_SHAPE_0,               /* void (void)                        */
	__FBX_SHAPE_1,               /* void (int)                         */
	__FBX_SHAPE_2,               /* void (int, siginfo_t *)            */
	__FBX_SHAPE_3,               /* void (int, siginfo_t *, void *)    */
};
/* Written under __eintr_handler_lock together with the action it describes.
 * Defined (with the firebox#J13 vfork undo record) above
 * __fbx_replace_action_locked, which saves it for a vfork child. */

static void __fbx_shape_probe(int sig, siginfo_t *si, void *uc)
{
	(void)sig; (void)si; (void)uc;
}

static int __fbx_reflect_shape(void (*fn)(void))
{
	__wasi_wasm_value_type_t args[4], res[2];
	__wasi_reflection_result_t rr;
	memset(&rr, 0, sizeof rr);
	if (__wasi_reflect_signature((__wasi_function_pointer_t)(uintptr_t)fn,
	                             args, 4, res, 2, &rr) != 0)
		return __FBX_SHAPE_DECLARED;
	if (rr.results != 0 || rr.arguments > 3) return __FBX_SHAPE_DECLARED;
	const __wasi_wasm_value_type_t ptr = sizeof(void *) == 8
		? __WASI_WASM_VALUE_TYPE_I64 : __WASI_WASM_VALUE_TYPE_I32;
	for (int i = 0; i < rr.arguments; i++)
		if (args[i] != (i == 0 ? __WASI_WASM_VALUE_TYPE_I32 : ptr))
			return __FBX_SHAPE_DECLARED;
	return __FBX_SHAPE_0 + rr.arguments;
}

/* The shape to record for a newly installed handler. CALIBRATED: the host must
 * first report this file's own 3-arg probe as 3-arg. A host that answers
 * `() -> ()` for everything (the JS backend for a module without the dynamic
 * linker's type map, wasmer js table.rs) fails the calibration, and every
 * handler keeps its declared convention instead of being called with no
 * arguments. */
static int __fbx_handler_shape_for(sighandler_t h)
{
	static volatile int trusted = -1;
	/* SIG_IGN is libc's own one-argument no-op (signal.c), whatever sa_flags
	 * says; SIG_DFL is never called. */
	if (h == SIG_IGN) return __FBX_SHAPE_1;
	if (h == SIG_DFL || h == 0) return __FBX_SHAPE_DECLARED;
	if (trusted < 0)
		trusted = __fbx_reflect_shape((void (*)(void))__fbx_shape_probe)
		          == __FBX_SHAPE_3;
	if (!trusted) return __FBX_SHAPE_DECLARED;
	return __fbx_reflect_shape((void (*)(void))h);
}

/* Call `h` for `sig`. `siginfo_flag` is the SA_SIGINFO convention the action
 * declared; `shape` is what __fbx_handler_shape_for found. `si` must be valid
 * whenever the call could pass it. */
static void __fbx_call_shaped(int shape, int siginfo_flag, sighandler_t h,
                              int sig, siginfo_t *si)
{
	if (shape == __FBX_SHAPE_DECLARED)
		shape = siginfo_flag ? __FBX_SHAPE_3 : __FBX_SHAPE_1;
	switch (shape) {
	case __FBX_SHAPE_0:
		((void (*)(void))(void *)h)();
		break;
	case __FBX_SHAPE_1:
		h(sig);
		break;
	case __FBX_SHAPE_2:
		((void (*)(int, siginfo_t *))(void *)h)(sig, si);
		break;
	default:
		((void (*)(int, siginfo_t *, void *))(void *)h)(sig, si, NULL);
		break;
	}
}

__attribute__((noinline))
static void __fbx_call_shaped_on_altstack(int shape, int siginfo_flag,
	sighandler_t h, int sig, siginfo_t *si, uintptr_t alt_top) {
	uintptr_t saved_sp;
	__asm__ volatile(__FBX_SP_GLOBALTYPE
		"global.get __stack_pointer\n"
		"local.set %0\n"
		: "=r"(saved_sp));
	__asm__ volatile(__FBX_SP_GLOBALTYPE
		"local.get %0\n"
		"global.set __stack_pointer\n"
		:
		: "r"(alt_top));
	__fbx_call_shaped(shape, siginfo_flag, h, sig, si);
	__asm__ volatile(__FBX_SP_GLOBALTYPE
		"local.get %0\n"
		"global.set __stack_pointer\n"
		:
		: "r"(saved_sp));
}

static void __fbx_invoke_handler(int shape, int siginfo_flag, sighandler_t h,
	int sig, siginfo_t *si, int on_alt, uintptr_t alt_top)
{
	/* firebox#MG7 — an ignored signal is discarded, never called. The legacy
	 * headers make SIG_IGN &__SIG_IGN, a callable no-op (#468), but the linux
	 * family's frozen ABI makes it musl's sentinel (void(*)(int))1, table slot
	 * 1, which this family reserves empty: calling it trapped "uninitialized
	 * element", so `signal(s, SIG_IGN); raise(s)` killed the process (by s,
	 * as a child; rc 129 at pid 1) where Linux returns (MEASURED, s = 1, 6,
	 * 10, 13, 15). For the legacy family this skips a call to a no-op. */
	if (h == SIG_IGN) return;
	if (on_alt) __fbx_call_shaped_on_altstack(shape, siginfo_flag, h, sig, si, alt_top);
	else __fbx_call_shaped(shape, siginfo_flag, h, sig, si);
}

/* firebox#SGV — a POSIX timer's signal was consumed (delivered to a handler or
 * a default action, or accepted by sigwait) on this thread. timer_create.c
 * defines it: it settles the timer that generated the instance (Linux re-arms a
 * timer and fixes its overrun when its signal is dequeued) and fills `si`'s
 * si_code/si_value/si_timerid/si_overrun when `si` is non-null. Weak, so a
 * program that never links the timer machinery pays one null test. */
extern void __fbx_timer_signal_consumed(int sig, siginfo_t *si) __attribute__((__weak__));

static inline void __fbx_note_consumed(int sig, siginfo_t *si)
{
	if (__fbx_timer_signal_consumed != NULL) __fbx_timer_signal_consumed(sig, si);
}

static void __fbx_dispatch_signal(int sig, int host_entry, int from_drain) {
	/* firebox#93A — SIGCANCEL(33): act on a pending ASYNCHRONOUS cancel at this
	 * cooperative delivery boundary (the #8B5 loop-header poll, or any syscall
	 * drain). This is the RUNNING-thread half of the #5RE deferred-cancellation
	 * model, completing its consumer matrix: (running, deferred) acts at a
	 * cancellation point via __testcancel; (parked, async) acts via
	 * __testcancel_async at the wait wrapper (pthread_cancel.c); (running,
	 * async) — this arm — is the "any point" a compute-bound thread reaches.
	 * Without it, an async pthread_cancel of a `for(;;)` spinner set the
	 * cancel flag but never acted (no syscall → no cancellation point), so
	 * pthread_join hung forever (functional/pthread_cancel TIMEOUT).
	 *
	 * POSIX: async cancellation (PTHREAD_CANCEL_ASYNCHRONOUS) is defined to take
	 * effect at ANY point when cancellation is ENABLED. canceldisable is
	 * honored: inside a PTHREAD_CANCEL_DISABLE bracket (including __timedwait's
	 * internal bracket) this no-ops and the wait wrapper's __testcancel_async
	 * (which deliberately ignores that internal bracket) acts instead — no
	 * double-exit. A DEFERRED cancel (cancelasync==0) also no-ops here: the wake
	 * was the effect and __testcancel acts at the next cancellation point.
	 *
	 * pthread_exit runs the pthread_cleanup_push handler LIFO walk + TSD dtors +
	 * detach publish + join-wake and never returns; the interrupted computation
	 * is ABANDONED (no asyncify rewind — the host unwinds the JIT frames via
	 * WasiError::ThreadExit). Placed at the very top, before the reserved-range
	 * drop and before any lock/in-handler bookkeeping (__eintr_handler_lock,
	 * __wasm_in_handler), so the no-return exit strands no lock or dispatch
	 * state. Keyed on sig==SIGCANCEL only: every other signal is byte-unchanged.
	 * The reserved-range drop below then narrows to 32/34 (SIGTIMER/SIGSYNCCALL,
	 * unused by wasix-libc); SIGCANCEL is no longer among the dropped. */
	if (sig == SIGCANCEL) {
		struct pthread *self = __pthread_self();
		if (self && self->cancel && self->cancelasync
		    && self->canceldisable == PTHREAD_CANCEL_ENABLE)
			pthread_exit(PTHREAD_CANCELED);
		return;
	}
	if (sig-32U < 3 || sig-1U >= _NSIG-1) {
		return;
	}

	/* firebox#43B / S5 — synchronous sigwait acceptance. If this thread is
	 * parked in sigtimedwait/sigwait/sigwaitinfo with `sig` in its awaited
	 * set, PEND it (do not dispatch the handler) so the waiter claims it
	 * synchronously. POSIX: a signal selected by sigwait is accepted by the
	 * waiting thread, NOT delivered to its handler, even if the signal is
	 * unblocked and has a handler installed (sigwaitinfo/3-1). Checked
	 * BEFORE the block tests because the awaited signal is typically also
	 * blocked (the usual pattern) but need not be (sigwaitinfo/3-1 installs
	 * a handler and does not block). __wasm_pend_signal wakes the waiter. */
	{
		struct pthread *self = __pthread_self();
		if (self) {
			int word = (sig - 1) / 32;
			int bit = 1 << ((sig - 1) % 32);
			if (self->sigwait_set[word] & bit) {
				/* firebox#6D9 — per-thread ONLY (no process-wide leak). */
				__wasm_pend_signal_selfonly(sig);
				return;
			}
		}
	}

	/* firebox#XH1 — INLINE-DELIVERY WINDOW. A bracketed blocking wrapper
	 * (see __fbx_inline_delivery_depth) has claimed responsibility for
	 * dispatching this signal itself, from GUEST code, the moment its host
	 * call returns. Pend it and return: running the handler here would run it
	 * on a nested host invocation made from inside the not-yet-returned
	 * syscall frame, and a handler that longjmps out (bash's
	 * `trap … TERM` -> sh_longjmp(wait_intr_buf)) cannot cross that frame.
	 *
	 * Checked AFTER the sigwait arm (a sigwait-accepted signal belongs to the
	 * waiter, not to the bracket) and BEFORE the block tests, which pend the
	 * same way — so the pend bookkeeping, the sigsuspend_tick wake, and
	 * sigpending(2)'s view are byte-identical to the already-supported
	 * "blocked -> pended" outcome. __wasm_inline_delivery_end() drains it. */
	if (__fbx_inline_delivery_depth > 0) {
		__wasm_pend_signal(sig);
		return;
	}

	/* Per-thread block — from pthread_sigmask, from a running handler's
	 * applied sa_mask, or from __block_all_sigs/__block_app_sigs (which
	 * firebox#35F folded into this same per-thread mask; they used to set a
	 * PROCESS-WIDE flag checked here, so a sibling thread's block window
	 * swallowed THIS thread's handler — firebox#NHJ). The signal is queued
	 * into the calling thread's own pending bitmask; pthread_sigmask on
	 * SIG_UNBLOCK (or SIG_SETMASK) and __restore_sigs drain and redeliver. */
	if (__wasm_thread_sig_blocked(sig)) {
		__wasm_pend_signal(sig);
		return;
	}

	/* firebox#HXF: a contended LOCK can enter the host and deliver another
	 * signal on this thread. Mask before acquisition as well as publication;
	 * __wasm_signal's blocked check above then pends without taking the lock.
	 * Sibling threads retain their own masks and can finish their lock wait. */
	unsigned long lock_mask[_NSIG/(8*sizeof(long))];
	__block_all_sigs(lock_mask);
	LOCK(__eintr_handler_lock);
	struct k_sigaction ksa = __eintr_handler_callbacks[sig];
	int shape = __fbx_handler_shape[sig];   /* firebox#SGV — the action's handler type */
	/* SA_RESETHAND: reset handler to SIG_DFL atomically with snapshot,
	 * so a concurrent sigaction() on another thread sees the reset. */
#ifdef __linux__
	/* firebox#BMF — only a handler that RUNS is reset. Linux resets the
	 * action when it delivers to a handler (`handle_signal` ->
	 * `signal_setup_done` clears the action under SA_ONESHOT); an ignored
	 * signal is discarded at generation and never gets there, so
	 * `sigaction(s, {SIG_IGN, SA_RESETHAND})` stays SIG_IGN however often s
	 * is raised. SIG_IGN is non-zero (musl's sentinel 1 here), so testing
	 * `handler != 0` reset it to SIG_DFL, and the next raise killed
	 * (gnulib test-sigaction; MEASURED both widths, Alpine abbc135a7d39 keeps
	 * SIG_IGN). The legacy family has the same test; it is left as it was. */
	if (ksa.handler != 0 && ksa.handler != SIG_IGN && (ksa.flags & SA_RESETHAND)) {
		/* firebox#HJK — and only the handler. Linux's get_signal resets
		 * `ka->sa.sa_handler = SIG_DFL` under SA_ONESHOT and leaves sa_flags
		 * and sa_mask as they were, so {handler, SA_RESETHAND|SA_NOCLDWAIT}
		 * keeps autoreaping after the first delivery, and sigaction(s, 0,
		 * &old) still reports the flags. */
		struct k_sigaction ksa_default = ksa;
		ksa_default.handler = SIG_DFL;
		__fbx_replace_action_locked(sig, &ksa_default, __fbx_sa_flags[sig]);
		__fbx_handler_shape[sig] = __FBX_SHAPE_DECLARED;
		if (sig == SIGCHLD) (void)__fbx_sigchld_action_changed();
	}
#else
	if (ksa.handler != 0 && (ksa.flags & SA_RESETHAND)) {
		const struct k_sigaction ksa_default = { .handler = SIG_DFL };
		__fbx_replace_action_locked(sig, &ksa_default, 0);
		__fbx_handler_shape[sig] = __FBX_SHAPE_DECLARED;
	}
#endif
	UNLOCK(__eintr_handler_lock);
	/* This dispatch already owns the callback. Restore only the mask here:
	 * pending frames must be prepared AFTER applying this action's sa_mask,
	 * below, rather than consumed by __restore_sigs before that point. */
	__wasm_restore_handler_mask(lock_mask);

	/* SA_NODEFER recursion guard. Without SA_NODEFER, don't re-enter
	 * the same signal's handler; enqueue instead. */
	if (!(ksa.flags & SA_NODEFER)) {
		if (__wasm_in_handler[sig] > 0) {
			__wasm_pend_signal(sig);
			/* The lock window may have pended other, now-unblocked signals.
			 * This signal's active guard keeps it out of the drain. */
			__wasm_drain_pending_sigs();
			return;
		}
	}
	/* firebox#QY4 — from here to the pop below, every piece of handler state
	 * this dispatch sets is marked in its record as it is set. */
	struct __fbx_handler_frame *__fbx_frame = __fbx_handler_frame_push(sig, host_entry);
	if (!(ksa.flags & SA_NODEFER)) {
		__wasm_in_handler[sig] = 1;
		if (__fbx_frame) __fbx_frame->in_handler = 1;
	}

	/* Dispatch decision tree (#468 fix — fnptr-as-sentinel collision):
	 *
	 *   ksa.handler != 0    → user handler (or SIG_IGN, which is
	 *                         &__SIG_IGN — a real no-op function in
	 *                         wasix-libc, not the upstream-musl literal
	 *                         (void*)1 sentinel). Call it; SIG_IGN
	 *                         self-implements "ignore" by being a no-op.
	 *   default_handler != 0 → SIG_DFL with the libc default installed.
	 *   else                → SIG_DFL with no default: drop. Correct for
	 *                         SIGCHLD/SIGURG/SIGWINCH (POSIX "ignore"
	 *                         default) when no handler is registered.
	 *
	 * Previously the dispatch arm carried `(uintptr_t)ksa.handler != 1`
	 * as a SIG_IGN guard inherited from upstream musl (where SIG_IGN is
	 * the in-band sentinel `(void(*)(int))1`). That guard is double-wrong
	 * on wasix-libc: (a) wasix-libc's <signal.h> already redefines
	 * SIG_IGN to `&__SIG_IGN` (a real callable no-op function in
	 * src/signal/signal.c) precisely BECAUSE wasm function pointers are
	 * __indirect_function_table indices and literal 1 IS a valid slot;
	 * (b) the guard then mis-rejects any real handler that wasm-ld
	 * happens to place at table slot 1 — silently dropping every signal
	 * for the smallest possible C canary. See #468 RCA + class lesson
	 * class_lesson_wasm_fnptr_is_table_index_not_address. */
	int handler_ran = 0;
	if (ksa.handler != 0) {
		/* SA_SIGINFO 3-arg calling convention (#WJJ).
		 *
		 * POSIX: when SA_SIGINFO is set in sa_flags, the handler was
		 * registered via the union's sa_sigaction member and MUST be
		 * called as `void (*)(int, siginfo_t *, void *)`, not the
		 * 1-arg sa_handler form. On wasm this is not merely an ABI
		 * nicety: function pointers are __indirect_function_table
		 * indices and `call_indirect` validates the STATIC signature
		 * at the call site against the callee's real type. Calling a
		 * 3-arg sa_sigaction handler through the 1-arg `void(*)(int)`
		 * ksa.handler type traps with "indirect call type mismatch"
		 * BEFORE the handler body runs — which is exactly why the
		 * Open POSIX sigaction/19-* and sigaction/6-* SA_SIGINFO
		 * tests reported "The sa_handler was not called" (the trap
		 * unwinds the runtime callback; the test's `called` flag is
		 * never set). See #WJJ + #17H (W1 fixed the host-side
		 * delivery enqueue; this fixes the libc-side convention).
		 *
		 * siginfo_t is built on this dispatch frame; it stays live
		 * for the entire (synchronous) handler call. Only si_signo is
		 * authoritative from the libc layer — the __wasm_signal export
		 * receives only the signal number, so si_code/si_pid/si_uid/
		 * si_value have no faithful source here and are zeroed (musl's
		 * own minimal-siginfo behavior for signals lacking queued
		 * info). SI_USER remains the legacy fallback when the host supplies
		 * no sender metadata; RT self-signals carry their actual code in the ring.
		 * The ucontext argument is passed as NULL: every Open POSIX
		 * sigaction test marks it unused and never dereferences it,
		 * and wasm has no machine context to materialize.
		 *
		 * The handler is stored as void(*)(int); cast to the 3-arg
		 * type so the emitted call_indirect carries the matching
		 * (i32, i32, i32) signature the SA_SIGINFO callee expects. */
		/* firebox#9PX — when SA_ONSTACK is set and a valid alt stack is
		 * registered (and we're not already on it), run the handler on
		 * the alternate stack. The altstack_onstack depth guard makes
		 * sigaltstack(2) report SS_ONSTACK / refuse a mid-handler swap,
		 * and prevents a nested SA_ONSTACK delivery from re-switching. */
		int on_alt = __fbx_should_use_altstack(&ksa);
		uintptr_t alt_top = on_alt ? __fbx_altstack_top() : 0;
		if (on_alt) __fbx_altstack_depth++;
		if (on_alt && __fbx_frame) __fbx_frame->alt = 1;
		/* firebox signal-mask machinery — apply the handler's sa_mask
		 * (plus the handled signal unless SA_NODEFER) to this thread's
		 * blocked_sigmask for the handler's duration, restoring on
		 * return. This is what makes a signal raised-and-blocked inside
		 * the handler land in __wasm_pending_sigs so sigpending() reports
		 * it (sigpending/1-2, 1-3), and what gives the default (non-
		 * NODEFER) "same signal held pending during handler" behavior at
		 * the MASK layer (complementing the __wasm_in_handler recursion
		 * guard above). */
		int nodefer = (ksa.flags & SA_NODEFER) ? 1 : 0;
		unsigned long saved_mask[_NSIG/(8*sizeof(long))];
		__wasm_apply_handler_mask(&ksa, sig, nodefer, saved_mask);
		/* firebox signal-mask machinery — mark "a handler is executing on
		 * this thread" (per-thread depth) so __wasm_raise_self handles an
		 * in-handler self-raise in-guest (see its comment). And mark this
		 * signal's SA_NODEFER disposition active so the synchronous
		 * re-entry path fires for it. */
		struct pthread *__self_dispatch = __pthread_self();
		if (__self_dispatch) __self_dispatch->in_handler_depth++;
		if (nodefer) __wasm_nodefer_active[sig]++;
		if (__fbx_frame) {
			__fbx_frame->depth = __self_dispatch != 0;
			__fbx_frame->nodefer = nodefer;
		}
		/* firebox#SGV — every handler call below goes through
		 * __fbx_invoke_handler, which calls the handler with the type it
		 * was defined with (`shape`, recorded by sigaction) and falls back
		 * to the convention sa_flags declares. Every consumed instance is
		 * reported to the timer machinery first (__fbx_note_consumed), so
		 * a POSIX timer's si_overrun is filled and the timer settles. */
		if (ksa.flags & SA_SIGINFO) {
			siginfo_t si;
			/* firebox#C2Q/#HPT — RT-signal queued delivery. If sigqueue
			 * enqueued one or more siginfo records for this RT signal,
			 * deliver ONE handler invocation per queued record, in FIFO
			 * order, each carrying the real si_value/si_code/si_pid/si_uid.
			 * Linux delivers every queued instance of a now-unblocked RT
			 * signal back-to-back; the host coalesces the N self-nudges into
			 * ONE dispatch (WasiThread::signal dedups its pending Vec), so
			 * the guest — which owns the depth — drains the whole ring on
			 * this single dispatch. For a non-RT signal, or an RT signal with
			 * no queued record (a raise()/kill()-delivered RT), fall back to
			 * the minimal SI_USER siginfo (musl's behavior for a signal that
			 * carries no queued value). The handler's sa_mask (applied above)
			 * holds for the whole drain — `sig` stays blocked for its
			 * duration, identical to the per-delivery mask Linux re-applies,
			 * since every drained instance is the same signal number. */
			if (__fbx_rtsigq_pop_si(sig, &si) || __fbx_signal_info_fill_si(sig, &si)) {
				do {
					handler_ran = 1;
					__fbx_note_consumed(sig, &si);
					__fbx_prepare_pending_frame(sig, on_alt, alt_top, ksa.handler);
					__fbx_invoke_handler(shape, 1, ksa.handler, sig, &si,
					                     on_alt, alt_top);
				} while (__fbx_sig_is_rt(sig)
				         && (__fbx_rtsigq_pop_si(sig, &si)
				             || __fbx_signal_info_fill_si(sig, &si)));
			} else if (!__fbx_sig_is_rt(sig)) {
				handler_ran = 1;
				memset(&si, 0, sizeof si);
				si.si_signo = sig;
				si.si_code = SI_USER;
				/* firebox#SGV — a timer's standard signal carries no record;
				 * the timer machinery fills SI_TIMER/si_value/si_overrun. */
				__fbx_note_consumed(sig, &si);
				__fbx_prepare_pending_frame(sig, on_alt, alt_top, ksa.handler);
				__fbx_invoke_handler(shape, 1, ksa.handler, sig, &si,
				                     on_alt, alt_top);
			}
			/* firebox#PNB — RT signal, NO record consumed => deliver ZERO.
			 *
			 * This is the #VYD spurious-doorbell rule, which the 1-arg RT
			 * branch below has had since #VYD but this SA_SIGINFO branch did
			 * not: the host's WasiThread::signal dedups its pending Vec, so a
			 * second (coalesced) dispatch can land after a prior dispatch
			 * already drained the ring. Falling through to the SI_USER default
			 * invoked the handler an EXTRA time per surplus doorbell — Linux
			 * never over-delivers an RT signal.
			 *
			 * Safe because every genuine same-process RT instance is recorded
			 * in the ring BEFORE its doorbell — sigqueue (SELF arm), kill
			 * (kill.c self-RT arm), pthread_kill, aio (__aio_notify_signal),
			 * timer_create, raise of a BLOCKED signal (raise.c #RSQ), and
			 * raise of an UNBLOCKED signal (__wasm_raise_self pushes exactly
			 * one record before dispatching) — and every external instance is
			 * recorded in the host stash, drained by the `fill_si` arm above.
			 * So "RT dispatch with zero records" is *only* a surplus doorbell.
			 * Non-RT keeps the SI_USER default (its pending bitmask has no
			 * depth, so its dispatch carries no record by construction).
			 *
			 * Measured (RC-2 probe, wasm32, 2026-07-26): Open POSIX
			 * lio_listio/{4-1,7-1,15-1} count SIGRTMIN+1 completions and
			 * assert an exact total. Across 80 instrumented runs the genuine
			 * SI_ASYNCIO records were correct in EVERY run (7/7, 8/8); the
			 * only errors were surplus invocations carrying si_code SI_USER —
			 * this fallback firing on an empty ring.
			 *
			 * The drain includes the host FIFO. Two queues can notify
			 * the same blocked RT signal before its first dispatch. */
		} else if (__fbx_sig_is_rt(sig)) {
			/* firebox#VYD — 1-arg RT dispatch delivers RECORDS-ONLY.
			 *
			 * A 1-arg handler (installed via signal() or sigaction() without
			 * SA_SIGINFO — the regression/raise-race case) carries no siginfo,
			 * so it just needs the COUNT of queued instances. Drain the guest
			 * __fbx_rtsigq ring (self-raise via __wasm_raise_self/#RSQ, and
			 * cross-thread pthread_kill / self kill()/killpg via #VYD-G2), then
			 * the host external stash (cross-process kill/sigqueue via #EMN/#VYD-H1),
			 * calling the handler ONCE per record. This is the branch raise-race
			 * executes; before #VYD it called the handler once regardless of ring
			 * depth (under-delivering a queued RT signal to a 1-arg handler).
			 *
			 * If NO record is consumed, deliver ZERO (a spurious doorbell — the
			 * host WasiThread::signal Vec coalesces, so a second dispatch can land
			 * after the ring was already drained by a prior one; Linux never
			 * over-delivers). This closes the §3.4 over-count race that G2 opens.
			 * Every genuine RT instance is recorded exactly once before its
			 * doorbell (guest ring for same-process, host stash for external), so
			 * handler-invocation count == records consumed regardless of how many
			 * (coalesced) doorbells fire. The applied sa_mask holds across the
			 * whole drain (`sig` stays blocked), identical to Linux re-applying
			 * the mask per back-to-back delivery of the same signo. */
			siginfo_t si;
			while (__fbx_rtsigq_pop_si(sig, &si)) {
				handler_ran = 1;
				__fbx_note_consumed(sig, &si);
				__fbx_prepare_pending_frame(sig, on_alt, alt_top, ksa.handler);
				__fbx_invoke_handler(shape, 0, ksa.handler, sig, &si,
				                     on_alt, alt_top);
			}
			while (__fbx_signal_info_fill_si(sig, &si)) {
				handler_ran = 1;
				__fbx_prepare_pending_frame(sig, on_alt, alt_top, ksa.handler);
				__fbx_invoke_handler(shape, 0, ksa.handler, sig, &si,
				                     on_alt, alt_top);
			}
			/* no record consumed -> deliver ZERO (spurious doorbell) */
		} else {
			/* Standard signal (1..31): at-most-one-pending coalescing — deliver
			 * ONCE (the pending bitmask has no depth; unchanged pre-#VYD path).
			 * firebox#SGV — the instance's record is consumed with it, and a
			 * handler whose own type takes a siginfo still gets one.
			 * firebox#2FX (CMQ) — a host-queued record (another process's
			 * sigqueue, a queue notification, a host-coded SIGCHLD) is
			 * consumed the same way, so it never outlives its delivery. */
			siginfo_t si;
			if (!__fbx_rtsigq_pop_si(sig, &si) && !__fbx_signal_info_fill_si(sig, &si)) {
				memset(&si, 0, sizeof si);
				si.si_signo = sig;
				si.si_code = SI_USER;
			}
			handler_ran = 1;
			__fbx_note_consumed(sig, &si);
			__fbx_prepare_pending_frame(sig, on_alt, alt_top, ksa.handler);
			__fbx_invoke_handler(shape, 0, ksa.handler, sig, &si,
			                     on_alt, alt_top);
		}
		if (nodefer) __wasm_nodefer_active[sig]--;
		if (__self_dispatch) __self_dispatch->in_handler_depth--;
		__wasm_restore_handler_mask(saved_mask);
		if (on_alt) __fbx_altstack_depth--;
	} else {
		/* firebox#SGV — a default action consumes the instance too. */
		__fbx_stdsigq_discard(sig);
		__fbx_note_consumed(sig, NULL);
		if (default_handler != 0) default_handler(sig);
		/* firebox#2FX (CMQ) — SIG_DFL with no default handler drops the
		 * instance: drop its host record with it. */
		else (void)__fbx_signal_info_fill_si(sig, 0);
	}

	if (!(ksa.flags & SA_NODEFER)) {
		__wasm_in_handler[sig] = 0;
	}
	__fbx_handler_frame_pop();

	/* A handler actually RAN on this thread. Bump both wake counters:
	 *
	 *  - sigsuspend_tick: the sigtimedwait/sigwait family parks here and
	 *    must re-scan when any handler runs (a non-awaited signal's handler
	 *    advances the counter; the waiter re-checks for a claimable signal
	 *    and re-parks).
	 *  - sigdispatch_tick (firebox#XT7): sigsuspend(2) parks HERE, and only
	 *    a real handler dispatch (this point) bumps it — never the
	 *    enqueue/pend path. This lets sigsuspend observe that a signal was
	 *    actually DELIVERED (not merely pended behind its temporary mask)
	 *    and return -1/EINTR, preserving the POSIX rule that a signal
	 *    blocked by the sigsuspend mask stays pending until sigsuspend
	 *    returns and unblocks it.
	 *
	 * Touching the counters from the dispatch path (rather than from the
	 * handler itself) avoids forcing handlers to be sigsuspend-aware. */
	{
		struct pthread *self = __pthread_self();
		/* firebox#QMA: a default-ignored signal, SIG_IGN's callable no-op,
		 * or an empty RT doorbell ran no user handler. None can end pause
		 * or sigsuspend, or manufacture EINTR in the timed-wait funnel. */
		if (self && handler_ran && ksa.handler != SIG_IGN) {
			a_inc(&self->sigsuspend_tick);
			__wake(&self->sigsuspend_tick, 1, 1);
			/* firebox#JIT — the low 16 bits count handlers that ran WITHOUT
			 * SA_RESTART; an SA_RESTART handler advances only the high bits.
			 * Every other reader only asks whether the tick CHANGED. The
			 * cancellation-point restart (pthread_cancel.c,
			 * __fbx_cancel_nudge_restartable) asks whether a handler that
			 * makes Linux return EINTR ran during the call. */
			a_fetch_add(&self->sigdispatch_tick,
			            (ksa.flags & SA_RESTART) ? 0x10000 : 1);
			__wake(&self->sigdispatch_tick, 1, 1);
		}
	}
	/* A normal handler return releases its frame and recursion guard BEFORE
	 * delivering signals unblocked by that return. In-guest delivery cannot
	 * rely on a host nudge waiting until this function returns: an otherwise
	 * deliverable self-re-raise would just pend against the old guard forever.
	 * Still-blocked signals retain their bits in the drain. */
	struct pthread *self = __pthread_self();
	if (self && !from_drain) {
		for (int w = 0; w < __WASM_PENDING_WORDS; w++) {
			if ((*__fbx_thread_pending(self, w)) | (*__fbx_process_pending(w))) {
				__wasm_drain_pending_sigs();
				break;
			}
		}
	}
}

#ifndef __linux__
/* firebox#R0J — how many handlers ran on this thread, for pselect
 * (__cloudlibc_handler_ran_since, a weak reference). It is here, next to the
 * count, and not in pthread_cancel.c: a static program with one thread doesn't
 * link that file, so pselect never saw a handler and slept. Without this file
 * no handler can run. */
hidden int __fbx_cancel_nudge_tick(void)
{
	return __pthread_self()->sigdispatch_tick;
}
#endif

#if defined(__linux__) && defined(__wasm_exception_handling__)
/* firebox#QY4 — set when the host has said that an exception leaving a handler
 * it invoked continues into the code the signal interrupted: the host returns
 * it from the interrupted import, and the import's wrapper rethrows it into
 * the import's caller. Then an EH longjmp out of such a handler can reach the
 * setjmp beneath the import, as a longjmp crosses a signal frame on Linux.
 * Until the host says so (an older host; the browser, whose backend does not
 * rethrow), __fbx_sigjmp_unwind_eh_handlers refuses that jump loudly.
 *
 * The host says so once, as callback_signal registers __wasm_signal, by
 * dispatching signal 0: the number no signal has. Every older __wasm_signal
 * drops it, as it drops any number outside 1.._NSIG. Kept in memory, so a
 * fork() child inherits it and an exec'd image waits for its own.
 *
 * LINUX FAMILY ONLY (#ifdef __linux__): the legacy EH targets keep their
 * byte-identical objects, as for #HTJ. */
static volatile int __fbx_host_rethrows_handler_exceptions;
#endif

/* Only the host enters this export. Direct guest delivery uses the internal
 * dispatcher so an EH jump can distinguish an abandoned host invocation from
 * an ordinary guest frame. Snapshot jumps retain the host's rewind protocol. */
__attribute__((export_name("__wasm_signal")))
void __wasm_signal(int sig) {
#if defined(__linux__) && defined(__wasm_exception_handling__)
	if (sig == 0) {
		__fbx_host_rethrows_handler_exceptions = 1;
		return;
	}
#endif
	__fbx_dispatch_signal(sig, 1, 0);
}

/* firebox#VYD — deliver every queued RT signal that is currently deliverable on
 * THIS thread, synchronously in-guest. This is the raise()-boundary drain: Linux
 * delivers all deliverable pending signals at every kernel->user transition, so
 * each of regression/raise-race's 1000 raise() calls is a delivery point for the
 * 100 cross-thread SIGRTMIN+1 kills main fires concurrently — which is what lets
 * them land DURING the raise loop (where handler1's fork() hits `if(child)_exit`)
 * rather than during the later `while(c1<100)` spin (where a fork would inherit a
 * frozen c1 and hang — exactly Linux's own timing envelope for this test).
 *
 * Ring-DRIVEN (not pending-bit-driven): dispatches __wasm_signal(s) for every RT
 * signal with a non-empty ring, an installed user handler, unblocked on this
 * thread, and not already mid-dispatch. __wasm_signal drains the whole ring for
 * `s` (the #VYD 1-arg / SA_SIGINFO drain), so ONE call delivers the full queued
 * depth. Ring-driven so it is robust against the post-handler __wasm_drain_pending
 * host-re-raise clearing the pending bit while the ring records remain (that path
 * re-raises via the host, which DEFERS a self-target — thread_signal.rs — so it
 * cannot deliver inline; the ring is the depth truth and we drain it directly).
 *
 * We call __wasm_signal directly (as __wasm_raise_self's NODEFER arm already
 * does) — NOT __wasi_thread_signal — precisely because a self-target host nudge
 * is deferred, not dispatched. */
void __wasm_deliver_pending_rt_inline(void) {
	/* firebox#35F — the process-wide `__wasm_signals_blocked` early-return
	 * that stood here is gone; the per-signal `__wasm_thread_sig_blocked(s)`
	 * test in the loop below is the same predicate, correctly scoped to THIS
	 * thread, and now also carries __block_all_sigs/__block_app_sigs. */
	int looked = 0;
	for (int s = __FBX_RTSIG_MIN; s <= __FBX_RTSIG_MAX; s++) {
		if (__fbx_rtsigq_count(s) <= 0) continue;
		looked = 1;
		if (!__fbx_sigq_left(s, FBX_SIGQ_MINE)) continue;
		if (!__fbx_handler_installed(s)) continue;
		if (__wasm_in_handler[s] > 0) continue;
		if (__wasm_thread_sig_blocked(s)) continue;
		__fbx_dispatch_signal(s, 0, 0);
	}
	if (looked) __wasm_drain_pending_sigs();
}

/* firebox#1C4 — whether a default action met by the drain below is the host's.
 * Mostly libc carries it out itself, at once: an ignored signal is gone, a
 * fatal one ends the process here. Two it can't do:
 *   - stop the process;
 *   - drop a fatal signal in process 1. An init survives one from its own
 *     program, but one from outside `firebox run` is to end it, and only the
 *     host knows the sender. Dropped here it never learned of the signal, and
 *     the sender waited out its ten seconds. MEASURED: a process 1 that forks
 *     all the time, SIGTERM from outside; fork blocks the signal for a moment,
 *     and its bracket's drain took it.
 * A realtime signal stays as it was: its records are a queue of their own. */
static int __fbx_default_action_is_hosts(int sig) {
	switch (sig) {
	case SIGCHLD: case SIGURG: case SIGWINCH: case SIGCONT:
		return 0;
	case SIGTSTP: case SIGTTIN: case SIGTTOU:
		return 1;
	}
	return __fbx_sig_is_std(sig) && getpid() == 1;
}

/* firebox#XH1 — deliver every signal PENDED on this thread, synchronously in
 * guest code. The EINTR-return-boundary generalisation of
 * __wasm_deliver_pending_rt_inline above: same direct __wasm_signal(s) call
 * for the same reason, widened off the RT range onto the whole signal set and
 * driven by the per-thread pending bitmask rather than the RT rings.
 *
 * The exclusions mirror __wasm_signal's own early returns exactly, so a signal
 * this skips is one __wasm_signal would have pended anyway and stays pending:
 *   - sigwait_set: accepted by a parked sigwait on this thread, never
 *     delivered to a handler (POSIX sigwaitinfo/3-1). The waiter claims it.
 *   - __wasm_in_handler[s]: this signal's own non-SA_NODEFER handler is
 *     already on the stack; re-entering it is exactly what that guard forbids.
 *   - __wasm_thread_sig_blocked(s): blocked signals PEND, they do not deliver.
 *     __restore_sigs / pthread_sigmask(SIG_UNBLOCK) drain them later.
 * The reserved 32..34 range is dropped because __wasm_signal drops it.
 *
 * The pend bit is cleared BEFORE the dispatch, in the same atomic class the
 * guest uses everywhere for these words (a_and against a_or), so a handler
 * that re-raises the same signal re-pends cleanly rather than being swallowed
 * by a clear that happened after it. One instance is claimed per dispatch:
 * the thread's own, else the process's (firebox#KFC) — sigpending(2) must not
 * keep reporting a signal whose handler is running, and must keep reporting
 * the other instance if both were pending.
 *
 * The RT rings carry queued DEPTH that no single bit can represent, so the
 * ring-driven precedent runs too, after the bitmask pass. */
/* firebox#HD5 — the SA_RESTART vote of one inline drain: 1 iff at least one
 * USER HANDLER was dispatched and every one dispatched was installed with
 * SA_RESTART (signal(7): one handler without it makes the call fail EINTR).
 * The flags are sampled BEFORE the dispatch, which may SA_RESETHAND them. RT
 * signals drained by __wasm_deliver_pending_rt_inline do not vote — a restart
 * that depends only on them is conservatively refused (EINTR, as before).
 * The linux family no longer takes this vote's answer: firebox#HQB, see
 * __wasm_inline_delivery_end_restart. */
static int __wasm_deliver_pending_inline_vote(void) {
	struct pthread *self = __pthread_self();
	if (!self) return 0;
	int ran = 0, all_restart = 1;
	for (int s = 1; s < _NSIG; s++) {
		if (s - 32U < 3) continue;
		int word = (s - 1) / 32;
		int bit = 1 << ((s - 1) % 32);
		if (!(((*__fbx_thread_pending(self, word)) | (*__fbx_process_pending(word))) & bit)) continue;
		if (self->sigwait_set[word] & bit) continue;
		if (__wasm_in_handler[s] > 0) continue;
		if (__wasm_thread_sig_blocked(s)) continue;
		/* firebox#KFC — claim ONE instance: this thread's own, else the
		 * process's (see __wasm_drain_pending_pass). Clearing both bits here
		 * delivered two pending instances once. */
		if (!__fbx_claim_pending_bit(__fbx_thread_pending(self, word), bit) &&
		    !__fbx_claim_pending_bit(__fbx_process_pending(word), bit))
			continue;
		unsigned long lock_mask[_NSIG/(8*sizeof(long))];
		__block_all_sigs(lock_mask);
		LOCK(__eintr_handler_lock);
		struct k_sigaction ksa = __eintr_handler_callbacks[s];
		UNLOCK(__eintr_handler_lock);
		__wasm_restore_handler_mask(lock_mask);
		if (ksa.handler != SIG_DFL && ksa.handler != SIG_IGN && ksa.handler != 0) {
			ran = 1;
			if (!(ksa.flags & SA_RESTART)) all_restart = 0;
		} else if (ksa.handler == SIG_DFL && __fbx_default_action_is_hosts(s)) {
			__fbx_default_action_by_host((int)__fbx_self_delivery_tid(), s);
			continue;
		}
		__fbx_dispatch_signal(s, 0, 0);
	}
	__wasm_deliver_pending_rt_inline();
	return ran && all_restart;
}

void __wasm_deliver_pending_inline(void) {
	(void)__wasm_deliver_pending_inline_vote();
}

/* firebox#XH1 — open an inline-delivery window on this thread. A blocking libc
 * wrapper brackets its host call with begin()/end() to take ownership of
 * dispatching any signal that arrives during the call. See
 * __fbx_inline_delivery_depth for the whole argument. */
#ifdef __linux__
/* firebox#HQB — this thread's sigdispatch_tick when its OUTERMOST bracket
 * opened. See __wasm_inline_delivery_end_restart. */
static __FBX_THREAD_LOCAL int __fbx_inline_delivery_tick;
#endif

void __wasm_inline_delivery_begin(void) {
#ifdef __linux__
	if (__fbx_inline_delivery_depth == 0) {
		struct pthread *self = __pthread_self();
		__fbx_inline_delivery_tick = self ? self->sigdispatch_tick : 0;
	}
#endif
	__fbx_inline_delivery_depth++;
}

/* firebox#XH1 — close the window and dispatch what pended inside it.
 *
 * THE DECREMENT HAPPENS FIRST, AND THAT IS LOAD-BEARING: the handler this
 * drains may not return (bash's TERM trap longjmps straight out of the
 * waitpid frame). Decrementing after the drain would leave the depth stuck >0
 * for the rest of the thread's life, silently converting every later signal
 * on this thread into a pend that nothing drains — a fail-open worse than the
 * defect. Decrementing first also means the drained handler runs with the
 * window CLOSED, so a signal it raises is dispatched normally rather than
 * being held behind our own bracket.
 *
 * Called unconditionally on EVERY exit from the bracket, not only the EINTR
 * one: a syscall that completed normally can still have pended a signal
 * inside the window, and that signal would otherwise wait for an unrelated
 * mask restore that may never come. */
void __wasm_inline_delivery_end(void) {
	(void)__wasm_inline_delivery_end_restart();
}

/* firebox#HD5 — __wasm_inline_delivery_end() that also answers the SA_RESTART
 * question for the bracketed call: nonzero iff the drain ran at least one user
 * handler and every one it ran carried SA_RESTART. A wrapper on the signal(7)
 * restart list (waitpid) re-issues its call when this is nonzero and the call
 * failed EINTR, which is the restart Linux performs in the kernel. Only the
 * OUTERMOST bracket drains, so a nested one answers 0 and leaves the decision
 * to the frame that actually dispatched.
 *
 * firebox#HQB (linux family) — the answer counts EVERY handler that ran on
 * this thread since the outermost bracket opened, not only those the drain's
 * own scan dispatched. The drain runs with the window closed (see above), so
 * another delivery path can run the pended signal's handler before the scan
 * reaches its number: the scan is a loop, its header polls the host whenever
 * the signal-poll epoch moved (wasmer #MXX moves it for every queued signal),
 * and a signal the poll dispatches ends in the post-handler drain, which
 * claims every pending bit. The scan then found the bit gone and voted "no
 * handler ran", so a waitpid whose every handler had SA_RESTART returned
 * EINTR (#HQB, LTP wait02 TBROK; MEASURED on a diagnostic provider: in every
 * escape one or two SA_RESTART handlers ran inside this call, none before the
 * bracket). signal(7): Linux restarts it. __fbx_dispatch_signal counts each
 * handler it runs in sigdispatch_tick (low 16 bits: without SA_RESTART; high
 * bits: with it, #JIT) whichever path ran it, so the delta over the window is
 * the whole set. RT handlers count too: one with SA_RESTART restarts, as on
 * Linux. */
int __wasm_inline_delivery_end_restart(void) {
	if (__fbx_inline_delivery_depth > 0)
		__fbx_inline_delivery_depth--;
	if (__fbx_inline_delivery_depth == 0) {
#ifdef __linux__
		(void)__wasm_deliver_pending_inline_vote();
		struct pthread *self = __pthread_self();
		if (!self) return 0;
		unsigned ran = (unsigned)self->sigdispatch_tick
		             - (unsigned)__fbx_inline_delivery_tick;
		return ran != 0 && (ran & 0xffffu) == 0;
#else
		return __wasm_deliver_pending_inline_vote();
#endif
	}
	return 0;
}

/* firebox in-handler self-raise — the raise()/pthread_kill() fast path
 * for a thread raising a signal to ITSELF while a signal handler is
 * currently executing on this thread. Returns 1 if the raise was handled
 * here (caller returns success WITHOUT the host __wasi_thread_signal
 * round-trip); 0 to fall through to the normal host delivery path.
 *
 * WHY this exists: while a handler runs on this thread, the host has set
 * its firebox#912 `in_signal_dispatch` guard, so a nested
 * __wasi_thread_signal is DEFERRED to the next syscall boundary instead
 * of being evaluated now. That breaks two POSIX behaviors that the
 * conformance suite exercises from inside a handler:
 *
 *   (1) BLOCKED self-raise (sigpending/1-2, 1-3): a signal in the
 *       handler's applied mask (sa_mask, or the handled signal itself
 *       absent SA_NODEFER) that is raised inside the handler must be held
 *       PENDING and be visible to sigpending() immediately. With the host
 *       deferring the raise, __wasm_signal never ran to record the pend,
 *       so sigpending() saw an empty set. We record the pend in-guest
 *       here, synchronously.
 *
 *   (2) SA_NODEFER UNBLOCKED self-raise (sigaction/22-*): a signal whose
 *       SA_NODEFER handler is currently running is NOT blocked, so a
 *       re-raise must RE-ENTER the handler immediately (Linux delivers it
 *       on the raise() syscall return path, nesting the handler before
 *       raise() returns). We dispatch __wasm_signal(sig) synchronously
 *       in-guest.
 *
 * `__wasm_in_any_handler` (a per-thread depth, bumped around every
 * handler call in __wasm_signal) scopes BOTH cases to the in-handler
 * window — the FIRST raise from main (no handler on the stack) always
 * takes the host path, so non-handler raise() semantics are unchanged.
 *
 * Re-entrancy safety of case (2): by the time the handler body runs,
 * __wasm_signal has already released __eintr_handler_lock (acquired and
 * released around the disposition snapshot, before the handler call), so
 * the nested __wasm_signal re-acquires it uncontended and does NOT
 * reproduce the firebox#912 deadlock window (the futex_register_held
 * syscall issued from INSIDE the lock's own contended acquire — a window
 * that does not overlap the handler body). */
int __wasm_signal_self(int sig, int code) {
	if (sig < 1 || sig >= _NSIG) return 0;
	struct pthread *to = code == SI_TKILL ? __pthread_self() : 0;
	if (__wasm_in_any_handler() > 0) {
		/* IN-HANDLER cases: each accepted RT raise owns one ring record, and
		 * a standard one its single slot (firebox#YZ2: the caller's pid and
		 * uid, with SI_TKILL or SI_USER, as Linux reports a self-signal). */
		/* Blocked by this thread's mask — which carries the active handler's
		 * applied sa_mask, any pthread_sigmask block, and (firebox#35F) any
		 * __block_all_sigs/__block_app_sigs window: hold pending in-guest so
		 * sigpending() reports it. */
		if (__wasm_thread_sig_blocked(sig)) {
			/* The in-handler fast path bypasses raise.c's blocked-RT
			 * enqueue too. Keep its depth before recording the pending bit. */
			if (__fbx_sig_is_rt(sig) || __fbx_sig_is_std(sig)) {
				union sigval sv = {0};
				(void)__fbx_sigq_push(to, sig, sv, code, getpid(), getuid(), 0);
			}
			__wasm_pend_signal(sig);
			return 1;
		}
		/* Unblocked AND this signal's SA_NODEFER handler is active: dispatch
		 * synchronously (immediate re-entry). */
		if (__wasm_nodefer_active[sig] > 0) {
			if (__fbx_sig_is_rt(sig) || __fbx_sig_is_std(sig)) {
				union sigval sv = {0};
				(void)__fbx_sigq_push(to, sig, sv, code, getpid(), getuid(), 0);
			}
			__fbx_dispatch_signal(sig, 0, 0);
			return 1;
		}
		/* firebox#QY4 (N1) — unblocked, a standard or realtime
		 * signal with a user handler, and that handler not already running:
		 * Linux delivers it on the raise() return path, nested inside this
		 * handler, before raise() returns. Deferring it to after the outer
		 * handler returned ran its handler late, and a siglongjmp in it then
		 * targeted a context whose frame had returned (MEASURED: SIGUSR1's
		 * handler raise(SIGUSR2)s, SIGUSR2's siglongjmps: the program printed
		 * its result twice, with garbage, rc 0). */
		if (__fbx_handler_installed(sig) &&
		    __wasm_in_handler[sig] == 0) {
			/* RT delivery consumes the ring even for a one-argument
			 * handler (#VYD): enqueue this instance before dispatch. */
			if (__fbx_sig_is_rt(sig) || __fbx_sig_is_std(sig)) {
				union sigval sv = {0};
				(void)__fbx_sigq_push(to, sig, sv, code, getpid(), getuid(), 0);
			}
			__fbx_dispatch_signal(sig, 0, 0);
			return 1;
		}
		/* Otherwise fall through to the host. The host's #912 guard will
		 * defer it to the next syscall boundary after the outer dispatch
		 * returns. */
		return 0;
	}

	/* firebox#VYD — TOP-LEVEL (not in any handler) unblocked RT self-raise with
	 * a real user handler installed: deliver SYNCHRONOUSLY in-guest, matching
	 * Linux's "an unblocked self-tkill delivers on the syscall-return path before
	 * raise() returns". This is what makes regression/raise-race's worker reach
	 * c0 == 1000 (1000 self-raise(SIGRTMIN) each deliver handler0 once) — before
	 * #VYD these coalesced into a single host-deferred delivery (the compute-bound
	 * worker makes no blocking syscall, so the host drain never runs → c0 == 1).
	 *
	 * Scoped narrowly so nothing else changes:
	 *   - RT only. A standard-signal self-raise keeps its host-deferred path
	 *     (at-most-one-pending coalescing is already conformant; no regression).
	 *   - Real user handler only (__fbx_handler_installed). SIG_DFL / SIG_IGN keep
	 *     the host path (host owns terminate/core/ignore + parent waitpid encoding).
	 *   - Unblocked only. A blocked RT self-raise keeps the host path and pends via
	 *     raise.c's #RSQ ring push.
	 *   - Not already mid-dispatch for `sig` (the in-handler arm above owns that).
	 *
	 * Push exactly ONE ring record then dispatch: __wasm_signal's #VYD RT 1-arg
	 * drain delivers exactly the records present (deliver-zero on none), so a
	 * synchronous self-raise must enqueue its own instance for the drain to find.
	 * Net-zero ring depth (pushed then immediately popped) — exactly Linux's
	 * queue-one-then-deliver-one for an unblocked self-directed RT signal. No host
	 * round-trip (a host nudge after in-guest delivery would double-deliver).
	 *
	 * Then drain any OTHER deliverable queued RT signal inline — the raise()
	 * boundary drain that lands raise-race's 100 cross-thread SIGRTMIN+1 kills
	 * DURING the raise loop (§__wasm_deliver_pending_rt_inline). */
	if (!__fbx_sig_is_rt(sig)) return 0;
	if (__wasm_thread_sig_blocked(sig)) return 0;
	if (!__fbx_handler_installed(sig)) return 0;
	if (__wasm_in_handler[sig] > 0) return 0;
	{
		union sigval sv;
		memset(&sv, 0, sizeof sv);
		(void)__fbx_sigq_push(to, sig, sv, code, getpid(), getuid(), 0);
	}
	__fbx_dispatch_signal(sig, 0, 0);
	__wasm_deliver_pending_rt_inline();
	return 1;
}

int __wasm_raise_self(int sig) {
	return __wasm_signal_self(sig, SI_TKILL);
}

/* Compatibility-only export. NOTHING IN THIS LIBC REQUESTS IT ANY MORE.
 *
 * firebox#35F removed the `__wasi_callback_signal("__wasm_signal_blocked")`
 * swap from __block_all_sigs/__block_app_sigs. (`__restore_sigs`'s
 * `__wasi_callback_signal("__wasm_signal")` STAYS — it is not the matching
 * swap-back any more but the post-fork re-arm; see the ⚠️ in block.c.) That
 * swap was process-wide — it retargeted the host's
 * single `inner.signal` slot for the whole instance — so it was the same
 * thread-locality defect as the flag, in a second guise, with a strictly worse
 * failure mode: a signal delivered to the blocking thread itself during the
 * window reached this no-op and was CONSUMED without even being pended.
 * Keeping __wasm_signal registered and letting the per-thread mask pend is the
 * faithful behavior.
 *
 * The export stays so an OLDER runtime, or an older object linked against this
 * libc, that still requests this callback name resolves it rather than seeing
 * "export not found" and setting inner.signal = None (which disables dispatch
 * process-wide). Delete it only once no shipped runtime requests the name. */
__attribute__((export_name("__wasm_signal_blocked")))
void __wasm_signal_blocked(int sig) {
	(void)sig;
}
#endif

#ifndef __wasilibc_unmodified_upstream
/* firebox#J13 — the vfork bracket around a child's dispositions (see
 * __fbx_sig_undo). vfork.c owns the record's storage, so this file, which
 * every program links, does not pull in malloc: it asks the size, hands
 * prepare() the zeroed block in the parent before the host is asked, the
 * child calls enter() as its first act, and on the parent's resume leave()
 * and end() put the parent's state back, after which vfork.c frees the block.
 * A vfork that never started (the host refused it) never entered it.
 *
 * firebox#3TX — enter() and leave() are the bracket's two edges, and each is
 * stores only: no host call and no loop, the two places the host delivers a
 * signal (process/vfork.c says why). */
static void __fbx_handler_frames_unwind(int keep, int rearm);

hidden size_t __fbx_sig_vfork_size(void)
{
	return sizeof(struct __fbx_sig_vfork_undo) + sizeof(struct __fbx_vfork_pend);
}

/* In the parent, before the host is asked: what the close puts back. A
 * handler the host runs at proc_fork's entry is the parent's and returns with
 * all of it as it was; one that leaves by siglongjmp leaves the record unused. */
hidden void __fbx_sig_vfork_prepare(void *block)
{
	struct __fbx_sig_vfork_undo *u = block;
	u->callback_registered = __eintr_callback_registered;
	u->terminating_sig = __fbx_terminating_sig;
	struct pthread *self = __pthread_self();
	if (self) memcpy(u->blocked, self->blocked_sigmask, sizeof u->blocked);
	u->handler_frames = __fbx_handler_frame_count;
	u->abort_final_tid = __fbx_abort_final_tid;
	u->inline_delivery_depth = __fbx_inline_delivery_depth;
	u->pend = (struct __fbx_vfork_pend *)(u + 1);
	u->pend_outer = __fbx_vfork_pend;
	u->outer = __fbx_sig_undo;
	u->depth = u->outer ? u->outer->depth + 1 : 1;
}

/* In the child, first: from here this thread's pending set is the child's,
 * empty (the block is zeroed), and the parent's is out of its reach
 * (firebox#47K, fbx_vfork_pending.h); its sigaction() changes are recorded. */
hidden void __fbx_sig_vfork_enter(void *block)
{
	struct __fbx_sig_vfork_undo *u = block;
	__fbx_vfork_pend = u->pend;
	__fbx_sig_undo = u;
}

/* firebox#3TX — in the parent, first, as vfork() returns the child's pid.
 * Every signal is blocked on this thread and its pending set is the parent's
 * again, before any delivery point: a signal that arrives during the rest of
 * the close (__fbx_sig_vfork_close, whose locks are host calls) pends in the
 * parent's own set, judged by nobody until the parent's dispositions and mask
 * are back. The undo record is off too, so the rewrite is not itself
 * recorded. Stores only: the mask is written word by word, not by a loop.
 * `block` is the caller's record (0: whichever is open). Returns the record
 * to close, or 0 if the caller's child never entered it: then the open record
 * is not the caller's, and nothing is touched. */
static void fbx_vfork_block_all(void)
{
	struct pthread *self = __pthread_self();
	if (self) {
		/* SIGKILL and SIGSTOP are never in a mask (firebox#H2F). */
		const unsigned long all = -1UL;
		const unsigned long word0 = all & ~(1UL << (SIGKILL - 1)) & ~(1UL << (SIGSTOP - 1));
		_Static_assert(SIGKILL - 1 < 8 * sizeof(long) && SIGSTOP - 1 < 8 * sizeof(long),
		               "SIGKILL and SIGSTOP are in the mask's first word");
		_Static_assert(_NSIG / (8 * sizeof(long)) <= 4, "the mask is at most four words");
		volatile unsigned long *m = self->blocked_sigmask;
		m[0] = word0;
		if (_NSIG / (8 * sizeof(long)) > 1) m[1] = all;
		if (_NSIG / (8 * sizeof(long)) > 2) m[2] = all;
		if (_NSIG / (8 * sizeof(long)) > 3) m[3] = all;
	}
}

hidden void *__fbx_sig_vfork_leave(void *block)
{
	struct __fbx_sig_vfork_undo *u = __fbx_sig_undo;
	if (!u || (block && block != u)) return 0;
	fbx_vfork_block_all();
	__fbx_vfork_pend = u->pend_outer;
	__fbx_sig_undo = 0;
	/* The child left one when its exec went well. */
	__pthread_self()->result = 0;
	return u;
}

/* firebox#3TX — in the parent, before leave(block): a record open INSIDE the
 * caller's (`block` encloses it through `outer`) was entered by a vfork child
 * of the caller's child, and stayed open because the caller's child was
 * killed inside its own vfork() (A vforks B, B vforks C, C kills B): the host
 * ended B as A's child, and its bracket for C never closed. Leaves the
 * innermost such record, as leave() does, and returns it, for a close that
 * restores what it recorded and resumes nobody (__fbx_sig_vfork_close with
 * resume = 0); 0 when the open record is the caller's own, or not inside it.
 *
 * The pending set becomes the CALLER's, the live process whose vfork() is
 * returning, and not the one the record replaced: that was B's, which is freed
 * with B, and a signal for A dispatched during this close was lost in it.
 *
 * Records on one thread nest, so the open one is inside the caller's exactly
 * when it is deeper; walking `outer` instead is a loop, where a signal can be
 * delivered while the dead child's dispositions are still in force. */
hidden void *__fbx_sig_vfork_abandoned(void *block)
{
	struct __fbx_sig_vfork_undo *u = __fbx_sig_undo, *caller = block;
	if (!u || u->depth <= caller->depth) return 0;
	fbx_vfork_block_all();
	__fbx_vfork_pend = caller->pend_outer;
	__fbx_sig_undo = 0;
	return u;
}

/* The rest of the close, after __fbx_sig_vfork_leave, with every signal on
 * this thread held pending in the parent's set. */
hidden void __fbx_sig_vfork_close(void *block, int resume)
{
	struct __fbx_sig_vfork_undo *u = block;
	LOCK(__eintr_handler_lock);
	for (int sig = 1; sig < _NSIG; sig++) {
		unsigned long bit = 1UL<<(sig-1)%(8*sizeof(long));
		if (!(u->dirty[(sig-1)/(8*sizeof(long))] & bit)) continue;
		struct k_sigaction ksa = u->action[sig];
		__fbx_replace_action_locked(sig, &ksa, u->flags[sig]);
		__fbx_handler_shape[sig] = u->shape[sig];
	}
#ifdef __linux__
	/* firebox#HJK — the parent's SIGCHLD action is back; the host's mirror
	 * of it may hold the child's. Under the lock, as in __libc_sigaction. */
	if (u->dirty[(SIGCHLD-1)/(8*sizeof(long))] & 1UL<<(SIGCHLD-1)%(8*sizeof(long)))
		(void)__fbx_sigchld_action_changed();
#endif
	UNLOCK(__eintr_handler_lock);
	/* The child registered the dispatcher with ITS host process; a parent
	 * that had not asks again at its next sigaction(). */
	if (!u->callback_registered)
		a_store(&__eintr_callback_registered, 0);
	/* A child that died of a default action (abort() included) declared it
	 * here; that was the child's death, not the parent's. */
	a_store(&__fbx_terminating_sig, u->terminating_sig);
	/* And its abort() marked this thread as inside abort()'s final raise.
	 * Only this thread's mark: another thread's is its own abort(). */
	{
		struct pthread *self = __pthread_self();
		if (self && __fbx_abort_final_tid == self->tid)
			__fbx_abort_final_tid = u->abort_final_tid;
	}
	/* A child that died inside a handler (its own dispatch of one it
	 * inherited) never left it: the dispatcher's records of that handler,
	 * the recursion guard among them, are this thread's and would pend
	 * the parent's every later delivery of the signal. The parent is where
	 * it was at vfork(); a longjmp out of those handlers undoes the same,
	 * except that nothing is re-armed: the records were the child's
	 * dispatches, and the realtime instances they left queued were in the
	 * child's set, which went with the child (firebox#47K). The parent's
	 * set, current since leave(), is not touched. */
	__fbx_handler_frames_unwind(u->handler_frames, 0);
	__fbx_inline_delivery_depth = u->inline_delivery_depth;
	/* A vfork child's own bracket closing: its parent's is open again. */
	__fbx_sig_undo = u->outer;
	/* An abandoned record (__fbx_sig_vfork_abandoned): its parent is dead,
	 * and its mask and pending set went with it. The enclosing close
	 * restores and drains the live parent's. */
	if (!resume) return;
	/* The parent's mask, in place of leave()'s all-blocked one. What it
	 * leaves open and is pending is delivered now, by the parent's own
	 * dispositions: what arrived for this thread while the child ran or
	 * while this closed, and what the child sent it by tid
	 * (__fbx_vfork_tkill_lender), which nothing else will announce. */
	__wasm_restore_handler_mask(u->blocked);
	__wasm_drain_pending_sigs();
}
#endif

int __libc_sigaction(int sig, const struct sigaction *restrict sa, struct sigaction *restrict old)
{
	struct k_sigaction ksa, ksa_old;
#ifndef __wasilibc_unmodified_upstream
	/* Reject before callback registration, state changes, or sig-based indexing.
	 * A pure SIGKILL/SIGSTOP query remains valid; only replacement is forbidden. */
	if (sig-32U < 3 || sig-1U >= _NSIG-1 ||
	    (sa && (sig == SIGKILL || sig == SIGSTOP)))
		return __syscall_ret(EINVAL);
#endif
	if (sa) {
#ifdef __wasilibc_unmodified_upstream
		/* Native: SIG_IGN is the in-band sentinel (void(*)(int))1 and
		 * address 1 is unmapped, so `> 1UL` is the exact "real
		 * callable handler" filter. */
		if ((uintptr_t)sa->sa_handler > 1UL) {
#else
		/* Wasm: function pointers are __indirect_function_table
		 * indices; slot 1 is the first ordinary user-code slot.
		 * The `> 1UL` filter (companion to the SIG_IGN literal-1
		 * sentinel) would misclassify a real handler placed by
		 * wasm-ld at table slot 1 as SIG_IGN, failing to record it
		 * in handler_set and failing to set __eintr_valid_flag.
		 * wasix-libc redefines SIG_IGN as &__SIG_IGN (a real callable
		 * no-op function); the correct filter is therefore sentinel
		 * equality against the macros, not address-range arithmetic.
		 * See #468 RCA + class lesson
		 * class_lesson_wasm_fnptr_is_table_index_not_address. */
		if (sa->sa_handler != SIG_DFL && sa->sa_handler != SIG_IGN) {
#endif
			/* If pthread_create has not yet been called,
			 * implementation-internal signals might not
			 * yet have been unblocked. They must be
			 * unblocked before any signal handler is
			 * installed, so that an application cannot
			 * receive an illegal sigset_t (with them
			 * blocked) as part of the ucontext_t passed
			 * to the signal handler. */
			if (!libc.threaded && !unmask_done) {
#ifdef __wasilibc_unmodified_upstream
				__syscall(SYS_rt_sigprocmask, SIG_UNBLOCK,
					SIGPT_SET, 0, _NSIG/8);
#endif
				unmask_done = 1;
			}

			if (!(sa->sa_flags & SA_RESTART)) {
				a_store(&__eintr_valid_flag, 1);
			}
		}
		ksa.handler = sa->sa_handler;
		/* firebox#B16 L4b: musl 1.2.6's guard. riscv64 has no SA_RESTORER, so
		 * the linux family's wasm64 headers do not define it; the legacy
		 * headers define it at both widths. */
#ifdef SA_RESTORER
		ksa.flags = sa->sa_flags | SA_RESTORER;
		ksa.restorer = (sa->sa_flags & SA_SIGINFO) ? __restore_rt : __restore;
#else
		ksa.flags = sa->sa_flags;
#endif
		memcpy(&ksa.mask, &sa->sa_mask, _NSIG/8);
	}
#ifdef __wasilibc_unmodified_upstream
	int r = __syscall(SYS_rt_sigaction, sig, sa?&ksa:0, old?&ksa_old:0, _NSIG/8);
#else
	if (a_cas(&__eintr_callback_registered, 0, 1) == 0) {
		__wasi_callback_signal("__wasm_signal");
	}
	int r = 0;
	/* firebox#SGV — the handler's own type, asked of the host outside the
	 * lock and published with the action under it. */
	int shape = sa ? __fbx_handler_shape_for(sa->sa_handler) : 0;
	/* firebox#HXF: block only THIS thread while it may hold or wait for the
	 * disposition lock. In particular a process-directed SIGTERM delivered
	 * to the registrar must pend before __wasm_signal tries this same lock.
	 * Restore after releasing it and copying the query result, so a handler
	 * can safely call sigaction again. Never disable the process callback. */
	unsigned long lock_mask[_NSIG/(8*sizeof(long))];
	__block_all_sigs(lock_mask);
	LOCK(__eintr_handler_lock);
	ksa_old = __eintr_handler_callbacks[sig];
	if (sa) {
		__fbx_replace_action_locked(sig, &ksa, sa->sa_flags);
		__fbx_handler_shape[sig] = (unsigned char)shape;
	}
#ifdef __linux__
	/* firebox#HJK: Linux decides at a child's exit whether it is autoreaped
	 * (SIG_IGN or SA_NOCLDWAIT), and the exiting child's side of the host
	 * reads its parent's action from a mirror. Refresh it now, with the new
	 * action published, so an exit after this call is decided by it and an
	 * exit before it by the old one. Under the lock, so no sibling's
	 * sigaction(SIGCHLD, 0, &old) sees the action before the host does;
	 * every signal is blocked here, and the call only reads. */
	if (sa && sig == SIGCHLD) (void)__fbx_sigchld_action_changed();
#endif
	UNLOCK(__eintr_handler_lock);
#endif
	if (old && !r) {
		old->sa_handler = ksa_old.handler;
		old->sa_flags = ksa_old.flags;
		memcpy(&old->sa_mask, &ksa_old.mask, _NSIG/8);
	}
#ifndef __wasilibc_unmodified_upstream
	/* Callback re-arming is needed after fork, not after each disposition
	 * query/publication. Keep sigaction's uncontended path entirely in guest
	 * code; only an actual pending signal needs the post-unlock drain. */
	__wasm_restore_handler_mask(lock_mask);
	struct pthread *self = __pthread_self();
	if (self) {
		for (int w = 0; w < __WASM_PENDING_WORDS; w++) {
			if ((*__fbx_thread_pending(self, w)) | (*__fbx_process_pending(w))) {
				__wasm_drain_pending_sigs();
				break;
			}
		}
	}
#endif
	return __syscall_ret(r);
}

#ifdef __wasilibc_unmodified_upstream
int __sigaction(int sig, const struct sigaction *restrict sa, struct sigaction *restrict old)
{
	unsigned long set[_NSIG/(8*sizeof(long))];

	if (sig-32U < 3 || sig-1U >= _NSIG-1) {
		errno = EINVAL;
		return -1;
	}

	/* Doing anything with the disposition of SIGABRT requires a lock,
	 * so that it cannot be changed while abort is terminating the
	 * process and so any change made by abort can't be observed. */
	if (sig == SIGABRT) {
		__block_all_sigs(&set);
		LOCK(__abort_lock);
	}
	int r = __libc_sigaction(sig, sa, old);
	if (sig == SIGABRT) {
		UNLOCK(__abort_lock);
		__restore_sigs(&set);
	}
	return r;
}
#else
static int __sigaction_inner(int sig, const struct sigaction *restrict sa, struct sigaction *restrict old)
{
	unsigned long set[_NSIG/(8*sizeof(long))];

	if (sig-32U < 3 || sig-1U >= _NSIG-1) {
		errno = EINVAL;
		return -1;
	}

	/* firebox#XCJ — SIGKILL and SIGSTOP are uncatchable: their disposition
	 * cannot be changed (POSIX sigaction: "SIGKILL or SIGSTOP ... it is
	 * impossible to ... set the action for [them] to SIG_IGN ... or to a
	 * signal-catching function"). An attempt to install OR ignore a handler
	 * for either must fail with -1/EINVAL (Open POSIX sigaction/30-1, and the
	 * SIG_ERR path of signal/7-1 which routes through here). Only reject when
	 * actually changing the disposition (sa != NULL); a pure old-disposition
	 * query (sa == NULL) is harmless and left to fall through. */
	if (sa && (sig == SIGKILL || sig == SIGSTOP)) {
		errno = EINVAL;
		return -1;
	}

	/* Doing anything with the disposition of SIGABRT requires a lock,
	 * so that it cannot be changed while abort is terminating the
	 * process and so any change made by abort can't be observed. */
	if (sig == SIGABRT) {
		__block_all_sigs(&set);
		LOCK(__abort_lock);
	}
	int r = __libc_sigaction(sig, sa, old);
	if (sig == SIGABRT) {
		UNLOCK(__abort_lock);
		__restore_sigs(&set);
	}
	return r;
}

/* firebox#A70: Linux discards a pending signal when the program ignores it, or
 * sets it to a default that does (do_sigaction), for the process and for every
 * thread, blocked or not. One that comes later and is blocked is pending again. */
static void __fbx_discard_ignored(int sig, const struct sigaction *sa)
{
	const int w = (sig - 1) / 32, bit = 1u << (sig - 1) % 32;
	struct pthread *self = __pthread_self();
	if (sa->sa_handler != SIG_IGN && !(sa->sa_handler == SIG_DFL
	    && (sig == SIGCHLD || sig == SIGURG || sig == SIGWINCH || sig == SIGCONT)))
		return;
	if (!self) return;
	/* One the host still has for this thread was sent before, too. Without a
	 * block it is ignored as it comes. */
	if (__wasm_thread_sig_blocked(sig)) (void)__wasi_sched_yield();
	int found = __fbx_claim_pending_bit(__fbx_process_pending(w), bit);
	found |= __fbx_claim_pending_bit(__fbx_thread_pending(self, w), bit);
	/* A vfork child has one thread; the others are its parent's. */
	if (!__fbx_vfork_pend && self->next != self) {
		sigset_t set;
		__block_app_sigs(&set);
		__tl_lock();
		for (struct pthread *t = self->next; t != self; t = t->next)
			found |= __fbx_claim_pending_bit((volatile int *)&t->pending_sigs[w], bit);
		__tl_unlock();
		__restore_sigs(&set);
	}
	if (!found) return;
	siginfo_t si;
	while (__fbx_sigq_take(sig, &si, FBX_SIGQ_ALL)) __fbx_note_consumed(sig, &si);
	while (__fbx_signal_info_fill_si(sig, 0) >= 2);
	__fbx_note_consumed(sig, NULL);
	__wasm_drain_pending_sigs();
}

int __sigaction(int sig, const struct sigaction *restrict sa, struct sigaction *restrict old)
{
	if (default_handler == NULL) default_handler = &__default_handler;
	int r = __sigaction_inner(sig, sa, old);
	if (sa && !r) __fbx_discard_ignored(sig, sa);
	return r;
}
#endif

weak_alias(__sigaction, sigaction);

#ifdef __wasilibc_unmodified_upstream
#else
/* Currently, core_handler cannot be compiled in a rust program.
 * To keep that out of the compilation, the rust libc does not
 * use __sigaction above (which references __default_handler),
 * instead using this function to pass in a default handler of
 * its own. */
int __sigaction_external_default(int sig, const struct sigaction *restrict sa, struct sigaction *restrict old, sighandler_t _default_handler)
{
	if (default_handler == NULL) default_handler = _default_handler;
	int r = __sigaction_inner(sig, sa, old);
	if (sa && !r) __fbx_discard_ignored(sig, sa);
	return r;
}

weak_alias(__sigaction_external_default, sigaction_external_default);

__attribute__((export_name("__wasm_sigaction")))
int __wasm_sigaction(int sig, int action) {
	void (*a)(int);

	switch (action) {
		case __WASI_DISPOSITION_DEFAULT:
			a = SIG_DFL;
			break;
		case __WASI_DISPOSITION_IGNORE:
			a = SIG_IGN;
			break;
		default:
			return -1;
	}

	/* firebox#9AV — SIGKILL/SIGSTOP have a FIXED disposition that POSIX makes
	 * unchangeable, so #XCJ's `sigaction(SIGKILL, non-NULL, ...) -> EINVAL`
	 * guard is correct and stays. But this function is NOT the POSIX API: it is
	 * the host->guest disposition-RESTORE ABI, replaying a set the parent
	 * already holds. Replaying "SIGKILL is at its default" is a request for the
	 * state the guest is already in — a satisfied no-op, not a failed set — so
	 * report success without routing through __sigaction. Answering -1 here made
	 * __wasi_init_signals kill the guest before main (exit 71) for every parent
	 * whose SETSIGDEF set named SIGKILL, which is what libuv's sigfillset() does
	 * and what tini was hand-patched to avoid one guest at a time.
	 *
	 * IGNORE is deliberately NOT excused: an uncatchable signal cannot be
	 * ignored, that state is unrepresentable, and reporting success for it would
	 * be a false success (invariant 0). It stays -1/EINVAL — and per the loop in
	 * __wasi_init_signals a rejected entry no longer terminates the guest. */
	if (sig == SIGKILL || sig == SIGSTOP) {
		if (a == SIG_DFL) {
			return 0;
		}
		errno = EINVAL;
		return -1;
	}

	/* Not __sigaction: a signal that is ignored and blocked stays pending over
	 * exec, and this is the new program's start. */
	struct sigaction sa = { .sa_handler = a, .sa_flags = SA_RESTART };
	if (default_handler == NULL) default_handler = &__default_handler;
	if (__sigaction_inner(sig, &sa, NULL) < 0) {
		return -1;
	}

	return 0;
}

/* Force-link references for symbols shipped in archive members that a
 * linker wouldn't otherwise pull in when the only consumer-side reference
 * is a weak declaration (e.g. the wasix-libc regression harness probing
 * feature presence). By referencing them from sigaction.c — which is
 * always pulled in because crt1 calls __wasi_init_signals below — the
 * linker resolves these at link time. See issue #24.
 *
 * The symbols: sigsetjmp, siglongjmp (patch E); sigpending, sigsuspend
 * (patch F); mknodat (patch I); __fbx_signal_poll (firebox#8B5 HYBRID).
 * Declared with minimal prototypes here because src/signal/ doesn't have
 * setjmp.h / sys/stat.h in scope.
 *
 * firebox#8B5 HYBRID — __fbx_signal_poll is the cooperative signal-poll host
 * import (declared in libc-bottom-half/sources/__wasixlibc_firebox.c). The
 * wasmer `SignalPoll` middleware injects throttled `Call`s to it at loop
 * headers, but the import has no source-level caller (the middleware is the
 * caller, injected at compile time), so wasm-ld would GC it. Force-linking it
 * here — alongside the other always-present signal symbols — guarantees the
 * import is present in EVERY program's module so the middleware always has a
 * function-index to call. */
/* firebox#FD6: real prototypes, not K&R empty-parens. Under clang 22 / C23 an
 * empty `()` means `(void)`, which CONFLICTS with <setjmp.h>'s real prototypes
 * `int sigsetjmp(sigjmp_buf,int)` / `_Noreturn void siglongjmp(sigjmp_buf,int)`
 * (-Werror -Wdeprecated-non-prototype) whenever that header is in scope, breaking
 * every from-scratch EH libc rebuild. So match the header.
 * firebox#N2R: but the real prototypes reference the `sigjmp_buf` TYPEDEF, which
 * lives in <setjmp.h> — and sigaction.c only includes <signal.h>. In the EH
 * variant <setjmp.h> happened to be transitively in scope; in the --pic / static
 * / --threaded variants it is NOT, so clang K&R-parsed `sigsetjmp(sigjmp_buf,int)`
 * (sigjmp_buf as an unknown param NAME) and errored "expected identifier" at
 * `int`, breaking every from-scratch non-EH rebuild. Include <setjmp.h>
 * explicitly so `sigjmp_buf` is a visible type and the prototypes match the header
 * in ALL variants. (mknodat below keeps `()` — no conflicting prototype is in
 * scope for it, so it does not error; only address-taken for force-link.) */
#include <setjmp.h>
/* firebox#SGG: the declared names are PARENTHESIZED. On the EH shelves
 * <setjmp.h> now makes `sigsetjmp` and `siglongjmp` function-like MACROS, and
 * `sigsetjmp(sigjmp_buf, int)` here is a macro invocation by the preprocessor's
 * only rule — name followed by `(` — so the declaration expanded into
 * `extern int (__firebox_sigsetjmp_record(...), setjmp(...));` and the EH libc
 * stopped compiling. `(sigsetjmp)` is not followed by `(`, so it never expands,
 * while still declaring exactly the prototype #FD6 requires. The `&sigsetjmp`
 * uses in the force-link array below were already safe for the same reason. */
extern int (sigsetjmp)(sigjmp_buf, int);
extern _Noreturn void (siglongjmp)(sigjmp_buf, int);
extern int mknodat();
extern int __fbx_signal_poll(void);
__attribute__((used))
static void *__firebox_force_link_signals[] = {
	(void *)&sigsetjmp,
	(void *)&siglongjmp,
	(void *)&sigpending,
	(void *)&sigsuspend,
	(void *)&mknodat,
	(void *)&__fbx_signal_poll,
};

void __wasi_init_signals() {
    __wasi_errno_t err;
	int sigaction_ret;

	/* Ensure default_handler is set BEFORE any signal can be delivered.
	 * Otherwise a program that never calls sigaction() (e.g. a Rust
	 * binary like coreutils/ls that relies on wasix-libc's default
	 * dispositions) leaves default_handler == NULL, and the first
	 * signal that fires (commonly a pending SIGCHLD delivered across
	 * a proc_exec3 module swap) traps __wasm_signal with
	 * "uninitialized element". This used to be reached only via
	 * __sigaction, which __wasi_init_signals can skip entirely when
	 * the builder has no signal dispositions. */
	if (default_handler == 0) default_handler = &__default_handler;

	/* firebox#1QR — adopt the blocked signal mask this instance was spawned
	 * with, BEFORE the disposition replay below.
	 *
	 * POSIX says a posix_spawn'ed child inherits its parent's signal mask, and
	 * that POSIX_SPAWN_SETSIGMASK replaces that inherited value. Neither held on
	 * the WASIX path: the child is a NEW instance with NEW linear memory, so
	 * blocked_sigmask starts all-zero and the child ALWAYS began fully
	 * unblocked — while posix_spawn returned 0, which is the false success
	 * invariant 0 forbids. proc_spawn2 now records the correct mask host-side
	 * (the parent's live mask, or attr->__mask when SETSIGMASK was requested);
	 * this is where the child collects it.
	 *
	 * Order matters: the mask must be in place before any disposition is
	 * replayed and before __wasi_callback_signal registers the dispatcher below,
	 * so no signal can be dispatched against the wrong mask.
	 *
	 * ⛔ BEST-EFFORT, NEVER FATAL — the firebox#9AV posture the disposition loop
	 * below documents at length. __WASI_ERRNO_NOENT is the ordinary answer for a
	 * root process and for any host predating the call, and an old host does not
	 * export it at all; none of those may keep the guest from running. A
	 * non-Success simply leaves this instance's own startup mask alone, which is
	 * the pre-fix behaviour: the fix goes dormant, it does not go wrong.
	 *
	 * ⛔ NOENT means ABSENT, not "the empty mask". They are written differently on
	 * purpose: absent leaves the mask untouched, whereas a recorded value of 0
	 * is applied, because a parent asking for sigemptyset asked for a GUARANTEED
	 * clean mask and must get one. Folding the two would recreate the very bug
	 * for the callers who were most explicit.
	 *
	 * Bit n of the u64 is signal n+1 — the same indexing blocked_sigmask uses,
	 * and 64 bits is all of _NSIG. It is applied through pthread_sigmask so the
	 * SIGKILL/SIGSTOP invariant (firebox#H2F) and the pending drain are handled
	 * by the single authority that owns them rather than duplicated here. */
	{
		uint64_t spawn_mask;
		if (__wasix_proc_get_sigmask(&spawn_mask) == __WASI_ERRNO_SUCCESS) {
			sigset_t set;
			sigemptyset(&set);
			for (int sig = 1; sig <= 64 && sig < _NSIG; sig++) {
				if (spawn_mask & (1ULL << (sig - 1)))
					sigaddset(&set, sig);
			}
			(void)pthread_sigmask(SIG_SETMASK, &set, 0);
		}
	}

    __wasi_size_t signal_count;
    err = __wasi_proc_signals_sizes_get(&signal_count);
    if (err != __WASI_ERRNO_SUCCESS) {
        _Exit(EX_OSERR);
    }
	
	__wasi_signal_disposition_t *sig_dispositions = calloc(signal_count, sizeof(__wasi_signal_disposition_t));
    if (sig_dispositions == NULL) {
        _Exit(EX_SOFTWARE);
    }

    err = __wasi_proc_signals_get((uint8_t *)sig_dispositions);
    if (err != __WASI_ERRNO_SUCCESS) {
        free(sig_dispositions);
        _Exit(EX_OSERR);
    }

	/* firebox#9AV — a disposition entry we cannot apply must NEVER be fatal.
	 *
	 * This loop replays the disposition set inherited from the parent. On Linux
	 * there is no execve path where inheriting a disposition set can kill the
	 * child before main: unhandleable entries simply do not take effect. The
	 * previous `_Exit(EX_OSERR)` gave this host-supplied array veto power over
	 * whether the guest runs at all — one odd entry and the process died at
	 * exit 71 with no output, before main, indistinguishable from a crash.
	 *
	 * That is the class: the fatal-on-reject shape, not any one rejected signo.
	 * SIGKILL (the #XCJ interaction that surfaced this) is now a no-op success
	 * inside __wasm_sigaction, but an entry carrying an unknown disposition
	 * enum, a reserved RT signo, or an out-of-range signo would land here just
	 * the same. Skipping leaves that one signal at its default disposition —
	 * recoverable and observable; _Exit is neither. */
	for (int i = 0; i < signal_count; ++i) {
		sigaction_ret = __wasm_sigaction((int)sig_dispositions[i].sig, (int)sig_dispositions[i].disp);
		(void)sigaction_ret;
	}
	errno = 0;

	free(sig_dispositions);

	// Unconditionally register the signal handler at startup - otherwise, the host will
	// eat up signals that are sent before the first sigaction call.
	if (a_cas(&__eintr_callback_registered, 0, 1) == 0) {
		__wasi_callback_signal("__wasm_signal");
	}

	/* firebox#8B5 HYBRID — make the __fbx_signal_poll import a LIVE reference.
	 *
	 * The wasmer `SignalPoll` compiler middleware injects throttled `Call`s to
	 * the __fbx_signal_poll import at loop headers, but those injected calls do
	 * NOT exist in the source the linker sees — so without a real source-level
	 * caller, wasm-ld's --gc-sections DROPS the import entirely (the
	 * `__attribute__((used))` force-link array keeps the C symbol but not an
	 * import that nothing reachable CALLS). Then the middleware would have no
	 * function-index to call. Calling it ONCE here — from __wasi_init_signals,
	 * which crt1 always invokes before main — makes the import genuinely
	 * reachable so it survives GC. At init there are no pending signals, so the
	 * host drain is a no-op (one cheap host round-trip at process start). */
	(void)__fbx_signal_poll();
}
#endif

/* firebox#QY4 — setjmp's longjmp return: undo, innermost first, what every
 * handler dispatch recorded since the context was captured at depth `keep`
 * (see __fbx_handler_frames). Linux has nothing to undo but the mask, and
 * leaves the mask alone; so does this. Then, as a handler's return does,
 * deliver whatever the abandoned handlers held pending: a signal that
 * arrived while one ran was pended behind its __wasm_in_handler guard, which
 * nothing else would ever look at again. */
/* Undo the records above depth `keep`; with `rearm`, re-pend the realtime
 * instances each abandoned dispatch left queued. */
static void __fbx_handler_frames_unwind(int keep, int rearm) {
	int n = __fbx_handler_frame_count;
	if (keep < 0) keep = 0;
	if (n <= keep) return;
	struct pthread *self = __pthread_self();
	for (int i = n - 1; i >= keep; i--) {
		if (i >= __FBX_HANDLER_FRAMES) continue;
		struct __fbx_handler_frame *f = &__fbx_handler_frames[i];
		if (f->nodefer) __wasm_nodefer_active[f->sig]--;
		if (f->depth && self) self->in_handler_depth--;
		if (f->alt) __fbx_altstack_depth--;
		if (f->in_handler) __wasm_in_handler[f->sig] = 0;
		/* A jump may abandon an RT ring drain after consuming only its
		 * first record. The remaining instances are still pending on Linux;
		 * re-arm their bit so restoring the saved mask can deliver them. */
		if (rearm && __fbx_sigq_left(f->sig, FBX_SIGQ_THREAD))
			__fbx_rtsig_repend(f->sig);
		if (rearm && __fbx_sigq_left(f->sig, FBX_SIGQ_PROCESS))
			a_or(__fbx_process_pending((f->sig - 1) / 32), 1 << (f->sig - 1) % 32);
	}
	__fbx_handler_frame_count = keep;
}

void __fbx_sigjmp_unwind_handlers(int keep) {
	if (__fbx_handler_frame_count <= (keep < 0 ? 0 : keep)) return;
	__fbx_handler_frames_unwind(keep, 1);
	struct pthread *self = __pthread_self();
	int has_pending = 0;
	if (self) {
		for (int w = 0; w < __WASM_PENDING_WORDS; w++) {
			if ((*__fbx_thread_pending(self, w)) | (*__fbx_process_pending(w))) { has_pending = 1; break; }
		}
	}
	if (has_pending) __wasm_drain_pending_sigs();
}

#ifdef __wasm_exception_handling__
/* EH cannot catch across a host-created guest invocation unless the host
 * carries the exception through it (linux family, once the host has said it
 * does: firebox#QY4). Otherwise refuse before the throw instead of letting
 * the host consume it as a completed handler/fork continuation. In-guest
 * pending/nested delivery can unwind normally. Keep the legacy EH release
 * cells out until their host boundary is supported. */
void __fbx_sigjmp_unwind_eh_handlers(int keep) {
	int n = __fbx_handler_frame_count;
	int unsupported = n > __FBX_HANDLER_FRAMES;
#if defined(__linux__)
	/* firebox#QY4 — a host that rethrows a handler's exception carries this
	 * throw out of every host invocation it abandons (see
	 * __fbx_host_rethrows_handler_exceptions). */
	if (!__fbx_host_rethrows_handler_exceptions)
#endif
	for (int i = keep < 0 ? 0 : keep; i < n && i < __FBX_HANDLER_FRAMES; i++)
		if (__fbx_handler_frames[i].host_entry) unsupported = 1;
	if (unsupported) {
		static const char message[] =
			"longjmp: EH cannot abandon a host-invoked signal handler\n";
		(void)!write(2, message, sizeof message - 1);
		abort();
	}
	__fbx_sigjmp_unwind_handlers(keep);
}
#endif
