/* firebox#5X0: __FBX_THREAD_LOCAL */
#include <features.h>
#define _GNU_SOURCE
#include <unistd.h>

#include <signal.h>
#include <wasi/libc.h>
#ifdef __wasilibc_unmodified_upstream
#include "syscall.h"
#endif

#if defined(__wasilibc_unmodified_upstream)

pid_t vfork(void) {
  /* vfork syscall cannot be made from C code */
#ifdef SYS_fork
  return syscall(SYS_fork);
#else
  return syscall(SYS_clone, SIGCHLD, 0);
#endif
}

#else

#include <errno.h>
#include <stdlib.h>
#include "fbx_fork.h"

// firebox#J13: the per-process state this libc keeps in MEMORY.
//
// Linux's vfork child borrows the parent's memory and nothing else: its cwd,
// signal dispositions and rlimits are its own copies (clone(CLONE_VM|
// CLONE_VFORK), no CLONE_FS, no CLONE_SIGHAND). The host keeps a separate
// process for the child, but three pieces of per-process state live in libc
// memory here, which the child shares, so whatever the child changed in them
// before exec or _exit used to become the parent's: the cwd mirror (chdir.c),
// the signal dispositions (signal/sigaction.c) and the rlimit table
// (misc/setrlimit.c). MEASURED in both families: after a child's chdir, the
// parent's relative pathnames resolved in the child's directory; after a
// child's signal(SIGPIPE, SIG_DFL), the parent's SIG_IGN was gone.
//
// Each owner keeps its state copy-on-write for the vforking thread: the
// bracket below opens it in the child, as the child's first instructions on
// this thread, and closes it when the parent resumes, restoring what the
// child changed. The parent's resume always comes
// back through vfork(): the host resumes a parent it suspended in
// proc_fork(copy_memory = 0) inside vfork() (the non-EH arm below, and the
// linux family's fbx_vfork_host_owned), and in the setjmp form exec and _exit
// return into the parent and longjmp to the vfork() call site
// (__vfork_restore), which calls __vfork_internal again with a nonzero setjmp
// result.
//
// The owners are weak: a static link without chdir() or setrlimit() has no
// cwd mirror or rlimit table to protect. sigaction.o is in every link.
//
// The record is one heap block, allocated and filled in the parent before the
// host is asked. A vfork that cannot get it fails ENOMEM, which vfork(2)
// lists; the alternative, a child whose changes the parent inherits, is the
// defect.
//
// firebox#3TX: the bracket is in force exactly while the child runs, and both
// of its edges are instants at which no signal can be delivered to this
// thread. The host delivers a signal only where the guest calls it (a host
// call, or the poll it plants at loop headers), so an edge is code with
// neither: a few stores.
//
//   - Opening: in the CHILD, the first thing it does when proc_fork returns
//     0. The record was filled in the parent, so opening it is two pointer
//     stores (fbx_vfork_enter). It used to be opened in the parent before
//     proc_fork, whose entry is a delivery point: MEASURED (static wasm32
//     threads noneh, a sibling pthread_kill()ing the vforking thread), the
//     PARENT's handler ran there with the bracket open, its raise() was
//     pended into the child's words, and a handler that siglongjmp()ed out
//     of vfork() left the bracket open for good, after which every raise()
//     returned 0 and delivered nothing (3/3).
//   - Closing: in the PARENT, the first thing it does when vfork returns its
//     child's pid. __fbx_sig_vfork_leave blocks every signal on this thread
//     and points its pending set back at the parent's, in stores, before any
//     delivery point; the rest of the close then runs with every signal held
//     pending in the parent's own set, and its last step puts the parent's
//     mask back and delivers them, by the parent's dispositions. MEASURED
//     before, same cell: 609 of 615 handler runs that landed on the parent's
//     resume ran before the close, with the CHILD's dispositions and tables.
//
// A handler that siglongjmp()s out of vfork() at proc_fork's entry, before
// the child exists, leaves this block allocated and unreferenced: a leak of
// one record per such jump, and nothing else (no bracket was opened).
hidden size_t __fbx_sig_vfork_size(void);
hidden void __fbx_sig_vfork_prepare(void *);
hidden void __fbx_sig_vfork_enter(void *);
hidden void *__fbx_sig_vfork_leave(void *);
hidden void __fbx_sig_vfork_close(void *, int);
hidden void __fbx_vfork_child_unlock(void);   // _Fork.c
hidden void *__fbx_sig_vfork_abandoned(void *);
hidden size_t __fbx_rlimit_vfork_size(void) __attribute__((__weak__));
hidden void __fbx_rlimit_vfork_prepare(void *) __attribute__((__weak__));
hidden void __fbx_rlimit_vfork_enter(void *) __attribute__((__weak__));
hidden void __fbx_rlimit_vfork_close(void *) __attribute__((__weak__));
__attribute__((__visibility__("hidden"))) void __wasilibc_cwd_vfork_end(void) __attribute__((__weak__));

#define FBX_VFORK_ALIGN(n) (((n) + 15) & ~(size_t)15)

// firebox#47K: a vfork child may itself vfork, as on Linux, so brackets nest:
// each vfork() opens its own over whatever is open, each owner's record names
// the one it was opened inside, and the parent's resume closes the innermost.
// The grandchild's changes are then undone for the child exactly as the
// child's are for the parent.
//
// In the parent, before the host is asked: the record, filled with what the
// close puts back. Nothing is in force yet.
static void *fbx_vfork_prepare(void) {
  size_t sig = FBX_VFORK_ALIGN(__fbx_sig_vfork_size());
  size_t rl = __fbx_rlimit_vfork_size ? __fbx_rlimit_vfork_size() : 0;
  unsigned char *block = calloc(1, sig + rl);
  if (!block)
    return 0;
  __fbx_sig_vfork_prepare(block);
  if (rl)
    __fbx_rlimit_vfork_prepare(block + sig);
  return block;
}

// In the child, before anything else (see firebox#3TX above): stores only.
static void fbx_vfork_enter(void *block) {
  __fbx_sig_vfork_enter(block);
  if (__fbx_rlimit_vfork_enter)
    __fbx_rlimit_vfork_enter((unsigned char *)block +
                             FBX_VFORK_ALIGN(__fbx_sig_vfork_size()));
}

// In the parent, when vfork() returns its child's pid, before anything else.
//
// `block` is the record this call prepared, and only it is closed. A child
// can end before its first act (the host stops it while it rewinds into
// vfork(), killed or failing to resume), so it never entered the record and
// changed nothing: the record is freed and nothing is restored. The record
// open on this thread is then an outer one, this vforking process's own
// bracket when it is itself a vfork child, and closing it here would undo
// that bracket while its owner still runs (firebox#3TX, VWBV review).
// 0 closes the innermost open one: the setjmp form, whose resumed parent
// frame no longer holds the pointer and whose child always entered (it
// returns to the parent only by _exit or exec).
static void fbx_vfork_close(void *open, int resume) {
  __fbx_vfork_child_unlock();
  if (__fbx_rlimit_vfork_close)
    __fbx_rlimit_vfork_close((unsigned char *)open +
                           FBX_VFORK_ALIGN(__fbx_sig_vfork_size()));
  if (__wasilibc_cwd_vfork_end)
    __wasilibc_cwd_vfork_end();
  __fbx_sig_vfork_close(open, resume);
  free(open);
}

static void fbx_vfork_end(void *block) {
  // Records left open inside this one by a child killed in its own vfork():
  // innermost first, each putting back what it recorded. The first question is
  // asked outside the loop, whose head is a delivery point: once it is entered
  // every signal is blocked.
  void *abandoned = block ? __fbx_sig_vfork_abandoned(block) : 0;
  if (abandoned)
    do
      fbx_vfork_close(abandoned, 0);
    while ((abandoned = __fbx_sig_vfork_abandoned(block)));
  void *open = __fbx_sig_vfork_leave(block);
  if (!open) {
    free(block);
    return;
  }
  fbx_vfork_close(open, 1);
}

#if !defined(__wasm_exception_handling__)

hidden int __fbx_fork_nproc_refused(void);

// firebox#NC5: the legacy family's non-EH vfork, the host-owned form.
//
// proc_fork(copy_memory = 0) suspends the parent in the host and runs the
// child on this thread, in this memory, until it execs or ends however it
// ends; the host then resumes the parent here with the child's pid. That is
// what the linux family's fbx_vfork_host_owned asks for too, and both open the
// same bracket around it, because the child runs in the parent's memory.
//
// This used to be _fork_internal(0), which is fork()'s path: everything fork
// does to the CHILD's copy of memory it did here to the one memory there is,
// the parent's. MEASURED before, static wasm32 threads and nothreads noneh,
// where Alpine abbc135a7d39 differs: a signal pending and blocked in the
// parent at vfork() was gone after it, standard or realtime (its record too);
// a child's signal(SIGUSR2, SIG_IGN) was the parent's disposition afterwards;
// a parent with a second thread hung after vfork(); vfork() ran all three
// pthread_atfork handlers; an mq notification the child caused ran nowhere.
// What the child wrote, by mechanism:
//
//   - the pending set (_Fork, __fbx_clear_pending_on_fork): the parent's RT and
//     standard siginfo tables, its process-wide pending words and the
//     vforking thread's own, emptied. The child's empty set is the bracket's
//     (fbx_vfork_pending.h), and the parent's is never touched.
//   - the thread (_Fork): pthread_self()->tid set to the child's thread id,
//     the robust list cleared, the thread list cut to this thread,
//     threads_minus_1 = 0 and need_locks = -1. A parent with other threads
//     resumed believing it had none, its own tid the child's. The child now
//     keeps the borrowed thread's tid, as a Linux vfork child keeps the
//     parent's cached tid (sigaction.c, __fbx_self_delivery_tid, says whose
//     delivery each signal call means).
//   - every lock fork() makes safe for a copy (_fork_internal): the atfork
//     locks, malloc's, the thread-list lock and the vmlock zeroed, each other
//     thread's tid set to -1, the FILE locks of the parent's other threads
//     released and those of the vforking thread re-pointed at the child's tid.
//     The parent's threads were still running and holding them.
//   - pthread_atfork handlers (_fork_internal): the prepare and parent ones in
//     the parent, the child ones on the parent's memory. vfork runs none.
//   - aio (__aio_atfork): the child dropped the parent's aio map.
//
// So none of that runs. What is left is what Linux's vfork does: admission
// (RLIMIT_NPROC, as copy_process checks it for vfork too) and the bracket.
// The child's own per-process state that lives in memory (cwd mirror,
// dispositions, mask, rlimits, pending set) is the bracket's above. The
// child's errno and its writes to ordinary memory are the parent's, as on
// Linux.
//
// The child returns from this function and its caller's frames overwrite
// this frame's shadow stack. That is safe because the parent reads nothing
// from it after the host resumes it except `pid`, which the host writes as it
// resumes the parent.
pid_t vfork(void) {
  if (__fbx_fork_nproc_refused()) {
    errno = EAGAIN;
    return (pid_t)-1;
  }
  // firebox#J13, #3TX: the bracket's record (see above).
  void *block = fbx_vfork_prepare();
  if (!block) {
    errno = ENOMEM;
    return (pid_t)-1;
  }
  __wasi_pid_t pid = 0;
  __wasi_errno_t err = __wasi_proc_fork(__WASI_BOOL_FALSE, &pid);
  if (err != 0) {
    // The host refused: the child never ran.
    free(block);
    errno = __wasilibc_errno_from_wasi(err);
    return (pid_t)-1;
  }
  if (pid == 0)
    fbx_vfork_enter(block);
  else
    // The parent, resumed by the host after the child ended.
    fbx_vfork_end(block);
  return (pid_t)pid;
}

#else /* __wasm_exception_handling__ */

#include <setjmp.h>

// The jump buffers used by setjmp/longjmp to restore the parent context
// __vfork_jump_free_index points to the index of a buffer that can be
// overwritten. The other buffer should not be modified as it contains the
// jmp_buf that can be used to longjmp back to the parent context after
// proc_exit or proc_exec
__FBX_THREAD_LOCAL jmp_buf __vfork_jump[2];
__FBX_THREAD_LOCAL int __vfork_jump_free_index = 0;
// The pid of the vforked process
static __FBX_THREAD_LOCAL pid_t __child_pid;

// setjmp/longjmp based vfork implementation
//
// This implementation of vfork uses the wasix proc_vfork syscall to create a
// new process that shares the address space with the parent until proc_exec* or
// proc_exit2 is called. However the syscalls can not cause us to jump back to
// the point where vfork was called, so we use setjmp/longjmp to simulate that
// behavior.
//
// This should work fine, given that the guarantees of setjmp/longjmp and vfork
// mostly align with each other. The only major caveat is that we must call the
// setjmp in the function that called vfork, so vfork must be a macro and not a
// real function. It expands to
// `__vfork_internal(setjmp(__vfork_jump[__vfork_jump_free_index]))`.
//
// proc_exit and proc_exec both return in the parent process after the child has
// exited or execed, so we need to longjmp back to the original context in those
// cases.
#ifdef __linux__
// firebox#F8F, #TB5: the parent's way back from a vfork is the HOST's.
//
// The setjmp form below leaves the parent's continuation in guest frames the
// child runs on top of. The child reaches it only by calling _exit or exec;
// a child that dies any other way (a fault, a signal's default action)
// destroys it, and the parent could not be resumed: MEASURED, the parent
// ended with the child (status 139 as the run's root, status 0 and no output
// below it) where Linux's parent returns from vfork() and reaps WIFSIGNALED.
//
// proc_fork(copy_memory = 0) suspends the parent in the host instead, which
// resumes it however the child ends. It returns twice in this frame: 0 pid in
// the child, the child's pid in the parent. Every module of a linux-family
// program can be suspended this way (the driver instruments them all), so
// this is the family's vfork; the setjmp at the call site is then unused.
// ENOTSUP means this program cannot be suspended in place (a frame that
// cannot be unwound, an older host on a dynamic program) and is not a failed
// vfork: the setjmp form below still answers.
//
// Returns 1 with *out set when the host answered, 0 to fall back.
static int fbx_vfork_host_owned(void *block, pid_t *out) {
  __wasi_pid_t pid = 0;
  __wasi_errno_t err = __wasi_proc_fork(__WASI_BOOL_FALSE, &pid);
  if (err == __WASI_ERRNO_NOTSUP)
    return 0;
  if (err != 0) {
    free(block);
    errno = __wasilibc_errno_from_wasi(err);
    *out = (pid_t)-1;
    return 1;
  }
  if (pid == 0)
    fbx_vfork_enter(block);
  else
    // The parent, resumed by the host after the child ended.
    fbx_vfork_end(block);
  *out = (pid_t)pid;
  return 1;
}
#endif

pid_t __vfork_internal(int setjmp_result) {
  if (setjmp_result == 0) {
    // firebox#J13, #3TX: the bracket's record (see above).
    void *block = fbx_vfork_prepare();
    if (!block) {
      errno = ENOMEM;
      return (pid_t)-1;
    }
#ifdef __linux__
    pid_t host_owned;
    if (fbx_vfork_host_owned(block, &host_owned))
      return host_owned;
#endif
    // Swaps our env with a shallow clone
    int ret = __wasi_proc_fork_env(&__child_pid);
    if (ret != 0) {
      // Fork failed
      free(block);
      errno = __wasilibc_errno_from_wasi(ret);
      return (pid_t)-1;
    }
    // In the child from here: the bracket first (firebox#3TX).
    fbx_vfork_enter(block);

    // If the vfork was successful swap the jump buffers
    __vfork_jump_free_index = 1 - __vfork_jump_free_index;

    // If the vfork succeeded we are now in the child

    // In the child vfork returns 0
    return (pid_t)0;
  } else {
    // In the parent vfork returns the child pid, with the parent's own
    // per-process state back in place (firebox#J13).
    fbx_vfork_end(0);
    return __child_pid;
  }
}

/* Defined in src/setjmp/setjmplongjmp.c on this shelf. This is the SJLJ
 * half of the pair -- it throws the `__c_longjmp` tag that
 * WebAssemblyLowerEmscriptenEHSjLj's generated `try_table` catches. */
void __wasm_longjmp(void *env, int val);

// This function must be called in case proc_exit2 or proc_exec return without
// error
//
// ⛔ THIS MUST USE `__wasm_longjmp`, NOT THE C-VISIBLE `longjmp` (firebox#EHR
// regression, caught by the exec-argv-empty-element contract member).
//
// The buffer being restored here was NOT captured by libc. `vfork()` is a
// MACRO (unistd.h) that expands to
// `__vfork_internal(setjmp(__vfork_jump[...]))`, so the `setjmp` half compiles
// in the CONSUMER's translation unit -- and the toolchain we ship to consumers
// (wasixcc) passes `-mllvm --wasm-enable-sjlj`, which rewrites that call site
// into `__wasm_setjmp` plus a `try_table`. The jmp_buf therefore always holds
// an SJLJ `struct jmp_buf_impl`, never a `__wasi_stack_snapshot_t`.
//
// Calling the C-visible `longjmp` here routes into `__wasilibc_longjmp`
// (WASIX `stack_restore`), which reads that storage as a stack snapshot and
// traps -- `RuntimeError: unreachable`, no errno, no diagnostic. MEASURED
// 2026-09-09: the WASIX pair traps in a plain wasixcc-built EH guest even on a
// buffer it captured itself, because `stack_checkpoint` needs asyncify
// instrumentation these guests do not carry. So the WASIX mechanism is not an
// option on this shelf regardless of which half captured the buffer.
//
// This is NOT a reason to restore `-wasm-enable-sjlj` to libc's own CFLAGS.
// #EHSJ removed it so libc's C-visible setjmp/longjmp stopped emitting a
// `try_table` (which blocks `wasm-opt --asyncify`), and #EHR finished that
// because `weak_alias(setjmp, _setjmp)` is a non-call use of `@setjmp` the
// SJLJ pass refuses. Both of those stand. Naming the SJLJ helper directly is
// what lets vfork keep the mechanism its buffer is actually in without
// dragging the flag -- and without depending on a compile flag at all.
//
// No libc translation unit calls `vfork()`: the one that appears to,
// src/thread/clone.c, is inside `#if defined(__wasilibc_unmodified_upstream)`
// and compiles to an empty `clone.o` here. Consumers are the only callers, so
// the SJLJ capture above holds for every buffer that reaches this function.
#ifdef __linux__
/* The linux family's vfork() macro (musl-linux include/unistd.h) takes the
 * free buffer from here rather than naming the thread-locals itself. */
struct __jmp_buf_tag *__vfork_jmpbuf(void) {
  return __vfork_jump[__vfork_jump_free_index];
}

/* Reached only where the macro is not: a function pointer, (vfork)(), a TU
 * built without wasm EH. Its frame cannot be returned into, so it is fork,
 * which POSIX permits and musl's own generic vfork is. */
pid_t(vfork)(void) { return fork(); }
#endif

_Noreturn void __vfork_restore() {
  // Longjmp back to the vfork call site in the parent
  __wasm_longjmp(__vfork_jump[1 - __vfork_jump_free_index], 1);
  __builtin_unreachable();
}

#endif /* __wasm_exception_handling__ */

#ifndef __linux__
/* The bracket's first shape. The legacy family links libc.so with --export-all,
 * so these names were exports, and a libc that keeps its name keeps its
 * exports. No program calls them, and the bracket they opened is gone, so a
 * call stops the program. They go when the family does (firebox#B16). */
hidden void __fbx_sig_vfork_begin(void *block) { abort(); }
hidden void *__fbx_sig_vfork_end(void) { abort(); }
hidden void __fbx_rlimit_vfork_begin(void *block) { abort(); }
hidden void __fbx_rlimit_vfork_end(void) { abort(); }
#endif

#endif /* __wasilibc_unmodified_upstream */
