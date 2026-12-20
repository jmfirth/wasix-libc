/* firebox#5X0: __FBX_THREAD_LOCAL */
#include <features.h>
#define _GNU_SOURCE
#include <unistd.h>

#include <signal.h>
#include <wasi/libc.h>
#ifdef __wasilibc_unmodified_upstream
#include "syscall.h"
#endif

#if defined(__wasilibc_unmodified_upstream) ||                                 \
    !defined(__wasm_exception_handling__)

pid_t vfork(void) {
#ifdef __wasilibc_unmodified_upstream
  /* vfork syscall cannot be made from C code */
#ifdef SYS_fork
  return syscall(SYS_fork);
#else
  return syscall(SYS_clone, SIGCHLD, 0);
#endif
#else
  return _fork_internal(0);
#endif
}

#elif defined(__wasm_exception_handling__)

#include <errno.h>
#include <setjmp.h>
#include <stdlib.h>
#include "fbx_fork.h"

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
// bracket below opens it in the parent, before the host swaps in the child
// (which then runs on this same thread), and closes it when the parent
// resumes, restoring what the child changed. The parent's resume always comes
// back through this function: exec and _exit return into the parent and
// longjmp to the vfork() call site (__vfork_restore), which calls
// __vfork_internal again with a nonzero setjmp result.
//
// The owners are weak: a static link without chdir() or setrlimit() has no
// cwd mirror or rlimit table to protect. sigaction.o is in every link.
//
// The record is one heap block, allocated in the parent before the host is
// asked. A vfork that cannot get it fails ENOMEM, which vfork(2) lists; the
// alternative, a child whose changes the parent inherits, is the defect.
hidden size_t __fbx_sig_vfork_size(void);
hidden void __fbx_sig_vfork_begin(void *);
hidden void *__fbx_sig_vfork_end(void);
hidden size_t __fbx_rlimit_vfork_size(void) __attribute__((__weak__));
hidden void __fbx_rlimit_vfork_begin(void *) __attribute__((__weak__));
hidden void __fbx_rlimit_vfork_end(void) __attribute__((__weak__));
__attribute__((__visibility__("hidden"))) void __wasilibc_cwd_vfork_end(void) __attribute__((__weak__));

#define FBX_VFORK_ALIGN(n) (((n) + 15) & ~(size_t)15)

// firebox#47K: a vfork child may itself vfork, as on Linux, so brackets nest:
// each vfork() opens its own over whatever is open, each owner's record names
// the one it was opened inside, and the parent's resume closes the innermost.
// The grandchild's changes are then undone for the child exactly as the
// child's are for the parent.
static int fbx_vfork_begin(void) {
  size_t sig = FBX_VFORK_ALIGN(__fbx_sig_vfork_size());
  size_t rl = __fbx_rlimit_vfork_size ? __fbx_rlimit_vfork_size() : 0;
  unsigned char *block = calloc(1, sig + rl);
  if (!block)
    return -1;
  __fbx_sig_vfork_begin(block);
  if (rl)
    __fbx_rlimit_vfork_begin(block + sig);
  return 0;
}

// In the parent: after the child ended, or when the host refused the vfork
// (the child then never ran and nothing is rewritten).
static void fbx_vfork_end(void) {
  if (__fbx_rlimit_vfork_end)
    __fbx_rlimit_vfork_end();
  if (__wasilibc_cwd_vfork_end)
    __wasilibc_cwd_vfork_end();
  free(__fbx_sig_vfork_end());
}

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
static int fbx_vfork_host_owned(pid_t *out) {
  __wasi_pid_t pid = 0;
  __wasi_errno_t err = __wasi_proc_fork(__WASI_BOOL_FALSE, &pid);
  if (err == __WASI_ERRNO_NOTSUP)
    return 0;
  if (err != 0) {
    fbx_vfork_end();
    errno = __wasilibc_errno_from_wasi(err);
    *out = (pid_t)-1;
    return 1;
  }
  if (pid != 0)
    // The parent, resumed by the host after the child ended.
    fbx_vfork_end();
  *out = (pid_t)pid;
  return 1;
}
#endif

pid_t __vfork_internal(int setjmp_result) {
  if (setjmp_result == 0) {
    // firebox#J13: open the bracket in the parent (see above).
    if (fbx_vfork_begin() != 0) {
      errno = ENOMEM;
      return (pid_t)-1;
    }
#ifdef __linux__
    pid_t host_owned;
    if (fbx_vfork_host_owned(&host_owned))
      return host_owned;
#endif
    // Swaps our env with a shallow clone
    int ret = __wasi_proc_fork_env(&__child_pid);
    if (ret != 0) {
      // Fork failed
      fbx_vfork_end();
      errno = __wasilibc_errno_from_wasi(ret);
      return (pid_t)-1;
    }

    // If the vfork was successful swap the jump buffers
    __vfork_jump_free_index = 1 - __vfork_jump_free_index;

    // If the vfork succeeded we are now in the child

    // In the child vfork returns 0
    return (pid_t)0;
  } else {
    // In the parent vfork returns the child pid, with the parent's own
    // per-process state back in place (firebox#J13).
    fbx_vfork_end();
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

#endif /* defined(__wasilibc_unmodified_upstream) ||                           \
          !defined(__wasm_exception_handling__) */
