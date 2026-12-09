/*
 * firebox#B16 F: the host <-> libc contract the linux-family provider must
 * reproduce. FROZEN.
 *
 * ONE Firebox host serves both families. It recognises a libc by export NAME
 * and reads these objects straight out of guest memory: there is no guest
 * call, because the reader is often a thread parked in the host or spinning
 * in JIT'd code. So the linux provider defines every item below with the SAME
 * name, kind, element width and meaning as the legacy provider. The legacy
 * definitions live in libc-top-half/musl/src/signal/sigaction.c and
 * libc-bottom-half/sources/{__wasilibc_stack.c,__wasixlibc_firebox.c}. The
 * declarations here are the shapes, so a definition that drifts is a
 * conflicting-types error in the provider's own build.
 *
 * The 14 names are the `__fbx_*` string literals the host names (wasmer, pinned
 * rev 79265411; the S0 census counted the same 14 at d5cce4ab). firebox#HJK
 * adds a 15th, __fbx_sigchld_action_changed, which only this family imports.
 * There are three groups.
 *
 * Every shape below assumes _NSIG == 65 in BOTH families. The legacy headers
 * have it (MEASURED), and musl's generic <signal.h> has it, which the frozen
 * linux headers take unchanged. Signal words use LINUX bit order: signal n is
 * bit (n-1) of a little-endian word. That is also the order of the first 8
 * bytes of the linux family's 128-byte sigset_t, so a sigset prefix and a host
 * word agree.
 */
#ifndef FBX_HOST_CONTRACT_H
#define FBX_HOST_CONTRACT_H

#include <stdint.h>
#include <signal.h>

/* ---- the function-table reservation (SIG_* sentinels, #SB6) --------------
 * The linux headers take musl's values: SIG_DFL 0, SIG_IGN 1, SIG_HOLD 2,
 * SIG_ERR -1. libc-rs and Rust std hard-code these, and std's startup ignores
 * SIGPIPE with SIG_IGN = 1. On wasm a function pointer is an index into
 * __indirect_function_table, so slots 0, 1 and 2 must never hold a function,
 * or a handler could compare equal to a sentinel. SIG_ERR (all ones) is past
 * any table. The slots are reserved in BOTH families:
 *   - the loader starts the main module's table at MAIN_MODULE_TABLE_BASE = 3
 *     (L4c, which bumps WASMER_LINKER_JOURNAL_ABI 1 -> 2 so a base-1 snapshot
 *     is refused with "recapture");
 *   - a non-PIE linux main links with --table-base=3 (L1). wasm-ld refuses it
 *     for -pie/-shared, which the loader's base covers.
 * Acceptance: no function pointer is 0, 1 or 2, PIE and non-PIE, both
 * families. */
#define FBX_TABLE_RESERVED_SLOTS 3

/* ---- group 1: guest-defined objects the host reads (9) --------------------
 * Each data object is exported with `.export_name <sym>, <sym>`. wasm-ld then
 * emits an immutable global holding the object's linear address (i32 on
 * wasm32, i64 on wasm64). On a dylink tree the host re-resolves it
 * (Linker::backfill_disposition_addr_globals). Widths are fixed where the
 * host reads without pointer-width knowledge. */

/* Signal words. [0, W) has bit (sig-1) set when a REAL handler (not SIG_DFL
 * or SIG_IGN) is installed. [W] and [W+1] are the immutable version words
 * FBX_SIGNAL_MAGIC and its complement. [W+2, 2W+2) has bit (sig-1) set when
 * the disposition is SIG_IGN. W = 2 on wasm32 and 1 on wasm64: 64 signal bits
 * at both widths. */
#define FBX_SIGNAL_WORDS (_NSIG/(8*sizeof(long)))
#define FBX_SIGNAL_MAGIC 0x46425831UL /* "FBX1" */
extern unsigned long __fbx_handler_set[2*FBX_SIGNAL_WORDS+2];

/* The main thread's struct pthread base, published by __wasi_init_tp. A
 * spawned thread passes its own base in its spawn args. */
extern volatile uintptr_t __fbx_main_pthread;

/* offsetof(struct pthread, <field>). The host adds each one to a thread's
 * base, so struct pthread may reorder freely, but the FIELD TYPES are frozen:
 *   blocked_sigmask  unsigned long[_NSIG/(8*sizeof(long))]  (64 bits)
 *   pending_sigs     volatile int[(_NSIG+31)/32]             (3 words)
 *   sigsuspend_tick  volatile int  (a futex word; the host a_inc's and wakes it)
 */
extern const uint32_t __fbx_blocked_off;
extern const uint32_t __fbx_pending_off;
extern const uint32_t __fbx_sigsuspend_off;

/* Per-signal sa_flags, indexed by [sig] (not sig-1), 4 bytes at both widths.
 * Slot 0 is never a signal. It holds FBX_SA0_SHARED_PENDING ("FSP1"), which
 * declares the pending-set model: the process-wide __wasm_pending_sigs is the
 * kernel's shared_pending, and a thread's pending_sigs holds only signals
 * directed at that thread. It lives in .data so a fork child reads the same
 * tag. */
#define FBX_SA0_SHARED_PENDING 0x31505346u
extern volatile uint32_t __fbx_sa_flags[_NSIG];

/* The OUTERMOST default-action signal that is terminating the process (first
 * wins, by CAS against 0; never reset). 4 bytes at both widths. */
extern volatile int __fbx_terminating_sig;

/* Seqlock generation over handler_set, sa_flags and the dispositions: EVEN is
 * settled, ODD is mid-write. The host reports cannot-measure on an odd or a
 * changed value. 4 bytes at both widths. */
extern volatile uint32_t __fbx_disposition_gen;

/* A function export used as a capability. Its presence tells the host that a
 * longjmp out of a handler unwinds the handler state of every frame it
 * abandons. Without it, the host ends the program rather than lose the
 * signal. */
void __fbx_sigjmp_unwinds_handlers(void);

/* ---- group 2: host functions the guest imports (3) ------------------------
 * The import module is "wasix_32v1" on wasm32 and "wasix_64v1" on wasm64. The
 * signature is () -> i32 (a WASI errno). These are the namespace invariant 8
 * fixes, so the linux family imports them unchanged.
 *   __fbx_signal_poll           declared by libc (the cooperative signal
 *                               poll; the compiler's loop middleware calls the
 *                               module's import of it)
 *   __fbx_signal_poll_asyncify  inserted by the toolchain before Asyncify;
 *                               libc never declares or defines it
 *   __fbx_sigchld_action_changed  linux family only (firebox#HJK). sigaction
 *                               calls it after it publishes a new SIGCHLD
 *                               action, and the host refreshes its mirror of
 *                               the action there. A child's exit is decided
 *                               against that mirror (Linux decides autoreap
 *                               at the exit), and signal() otherwise makes no
 *                               host call. Always returns 0. */
int32_t __fbx_signal_poll(void);
int32_t __fbx_sigchld_action_changed(void);

/* ---- group 3: names the HOST appends to a module (3) ----------------------
 * The host's compiler middleware adds these as mutable exported globals:
 *   __fbx_signal_poll_budget    loop-poll down-counter
 *   __fbx_stack_guard_lo        thread stack guard window, low address
 *   __fbx_stack_guard_len       thread stack guard window, length (0 = off)
 * They are RESERVED. A provider (or any module) must never define them. */

/* ---- companions bound by the same host inventory (not __fbx_*) ------------
 * The host's libc-coupling inventory (libc_supersession.rs) also names, and
 * the linux provider therefore also keeps:
 *   volatile int __wasm_pending_sigs[(_NSIG+31)/32]  process-wide pending set,
 *       exported like group 1
 *   __wasm_signal, __wasm_signal_blocked             dispatch exports
 *   the TLS, asyncify, thread-bootstrap, sbrk and initializer exports, which
 *       no ABI value reaches
 * One host-WRITTEN record crosses the boundary: the proc_times import fills
 *   struct __fbx_proc_times { uint64_t utime_ns, stime_ns, cutime_ns,
 *                             cstime_ns; }
 * Its layout does not depend on the family or the width. */

#endif
