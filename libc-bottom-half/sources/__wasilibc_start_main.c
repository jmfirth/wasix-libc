// firebox#CTX — the program-startup sequence, owned by libc and NOT by crt1.
//
// `_start` (libc-bottom-half/crt/crt1-command.c) is linked into every
// executable. For a PIC thin main that means any behaviour it carries is frozen
// into the consumer's bytes and a startup fix reaches a consumer only by
// relinking it — #R0A (signals before constructors) was exactly such a fix and
// needed a full relink cascade. So `_start` is reduced to the two things only
// the executable can supply — its OWN linker-synthesized `__wasm_call_ctors`
// and the `__main_void` it binds (the program's, or libc's argv-marshalling
// wrapper) — and hands them here. Everything that is BEHAVIOUR (the run-once
// guard, TLS, signal state, the ctor/main/dtor order, the exit path) lives in
// this function, which a thin main imports from the shared libc provider and a
// static main pulls from libc.a. One source, both link models.

#ifdef _REENTRANT
#include <stdatomic.h>
extern void __wasi_init_tp(void);
#endif
#include <wasi/api.h>
#ifdef __linux__
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#endif
extern void __wasm_call_dtors(void);
extern void __wasi_init_signals(void);

/* firebox#HTJ — the program name, set where musl's `__init_libc(envp, argv[0])`
 * sets it: before constructors, for every main shape.
 *
 * LINUX FAMILY ONLY (#ifdef __linux__). The legacy targets compile this file
 * too, and their shared providers (libc-g*.so) are bound by generation, which
 * is a digest of the export/import interface. This fix leaves that interface
 * unchanged, so a legacy provider rebuilt with it would be new bytes under an
 * old generation, which the provider transaction refuses. The legacy-target
 * object is therefore byte-identical to the one built without this fix, and
 * the legacy names stay NULL until a legacy generation moves for another reason
 * (#HTJ).
 *
 * `program_invocation_name` and `program_invocation_short_name` are musl's
 * weak aliases of these two (src/internal/libc.c). On Linux the kernel puts
 * argv on the initial stack and `__libc_start_main` hands argv[0] to
 * `__init_libc`, which points both at it. Here nothing did: argv is fetched
 * only by `__main_void`, and only to call `main`, so all three names stayed
 * NULL in every process, and every `warn()`/`err()` and every gnulib
 * `error()` printed "(null): ..." where Linux prints "m4: ...".
 *
 * It is done HERE, not in `__main_void`, because this function is the one
 * start path every main shares: a main(void), a program-defined
 * `__main_void` (rustc's) and a main(argc, argv) all pass through it, and it
 * is libc (imported from the provider by a dynamic main, pulled from libc.a
 * by a static one), so it is a libc body fix, not a start-file one (see
 * crt1-command.c). An exec'd image is a new instance and runs it afresh; a
 * forked child inherits the values with the parent's memory.
 *
 * DIVERGENCE: on Linux `program_invocation_name == argv[0]`, the same
 * pointer. Here it is a copy of argv[0]'s bytes, because `__main_void` (in
 * the executable's own start file) fetches the argv that `main` receives
 * separately. The strings are equal; a program that rewrites argv[0] in
 * place does not see the change through these names.
 *
 * The argument vector is fetched into a scratch block and released; only
 * argv[0] is kept. An empty argument vector, or a fetch that fails, gives
 * "", as musl gives when it has neither argv[0] nor AT_EXECFN (`__main_void`
 * reports a failing fetch itself). */
#ifdef __linux__
extern char *__progname, *__progname_full;

static void init_progname(void) {
    char *pn = (char *)"";
    __wasi_size_t argc, buf_size;
    if (__wasi_args_sizes_get(&argc, &buf_size) == __WASI_ERRNO_SUCCESS && argc > 0 &&
        argc < SIZE_MAX / sizeof(char *) - 1 &&
        buf_size <= SIZE_MAX - ((size_t)argc + 1) * sizeof(char *)) {
        char **argv = malloc(((size_t)argc + 1) * sizeof(char *) + buf_size);
        if (argv) {
            char *buf = (char *)(argv + argc + 1);
            if (__wasi_args_get((uint8_t **)argv, (uint8_t *)buf) == __WASI_ERRNO_SUCCESS && argv[0]) {
                char *copy = strdup(argv[0]);
                if (copy)
                    pn = copy;
            }
            free(argv);
        }
    }
    __progname = __progname_full = pn;
    for (char *p = pn; *p; p++)
        if (*p == '/')
            __progname = p + 1;
}
#endif

/* firebox#ZVA — an uncaught C++ exception must reach std::terminate, and on
 * wasm EH nothing below this frame can decide "no handler"; see
 * __wasilibc_cxx_guard.c. The reference is WEAK so a program without
 * libc++abi does not link the guard (and its `try_table`); then the call is
 * direct, which is exactly what it was before. */
extern void __wasilibc_cxx_guarded_call(void (*fn)(void *), void *arg)
    __attribute__((__weak__));

static void guarded(void (*fn)(void *), void *arg) {
    if (__wasilibc_cxx_guarded_call)
        __wasilibc_cxx_guarded_call(fn, arg);
    else
        fn(arg);
}

static void call_void(void *fn) {
    ((void (*)(void))fn)();
}

struct main_call {
    int (*main_void)(void);
    int result;
};

static void call_main(void *p) {
    struct main_call *m = p;
    m->result = m->main_void();
}

void __wasilibc_start_main(void (*call_ctors)(void), int (*main_void)(void)) {
    // Commands should only be called once per instance. This simple check
    // ensures that the `_start` function isn't started more than once.
    //
    // We use `volatile` here to prevent the store to `started` from being
    // sunk past any subsequent code, and to prevent any compiler from
    // optimizing based on the knowledge that this is the program entrypoint.
#ifdef _REENTRANT
    static volatile _Atomic int started = 0;
    int expected = 0;
    if (!atomic_compare_exchange_strong(&started, &expected, 1)) {
	__builtin_trap();
    }
#else
    static volatile int started = 0;
    if (started != 0) {
	__builtin_trap();
    }
    started = 1;
#endif

#ifdef _REENTRANT
	__wasi_init_tp();
#endif

#ifdef __linux__
    // firebox#HTJ: musl's __init_libc order — the name exists before
    // signals, constructors and main (TLS above is all malloc needs).
    init_progname();
#endif

    /* firebox#R0A — signal state is established BEFORE constructors run,
     * because that is the order Linux has.
     *
     * On Linux the kernel installs the process signal mask (inherited, or
     * `attr->__mask` for POSIX_SPAWN_SETSIGMASK) and resets catchable
     * dispositions as part of `exec`, before the dynamic loader and before any
     * `.init_array` entry. A constructor therefore runs ON TOP of the final
     * signal state and its changes survive into `main`.
     *
     * With `__wasi_init_signals()` after `__wasm_call_ctors()` the opposite
     * held, and BOTH halves of it were destructive — MEASURED 2026-09-19 in a
     * spawned child whose constructor blocked SIGPIPE and installed a SIGUSR2
     * handler:
     *   - the `pthread_sigmask(SIG_SETMASK, ...)` that adopts the spawned mask
     *     (firebox#1QR) ERASED the constructor's block — observed mask was the
     *     requested {SIGTERM} alone, not {SIGTERM, SIGPIPE};
     *   - the inherited-disposition replay OVERWROTE the constructor's handler
     *     with the parent's SIG_IGN.
     * Neither is exotic: a constructor blocking SIGPIPE and a C++ static
     * initialiser installing a handler are ordinary Linux idioms, and both
     * failed silently — the guest saw a plausible mask, not an error.
     *
     * ⛔ Safe here and not merely earlier: `__wasi_init_tp()` above has already
     * established TLS, which is all `pthread_sigmask` and musl's
     * self-initialising malloc need. Data relocations are NOT a hazard either —
     * for a PIE main module the HOST applies them before `_start` is entered
     * (`__wasm_apply_data_relocs` / `__wasm_apply_tls_relocs` are called from
     * the wasix linker's main-module path and from `WasiEnv` instance init),
     * not from `__wasm_call_ctors`, so every pointer `__wasi_init_signals`
     * touches is already relocated. */
    __wasi_init_signals();

    // Constructors, `main` and destructors each run under the C++ guard: a
    // static initialiser, `main` and an atexit handler / static destructor are
    // all places an exception escapes to std::terminate on Linux. The exit
    // path below stays OUTSIDE — it is libc's, and throws nothing.

    // The executable's linker-synthesized constructor runner.
    guarded(call_void, (void *)call_ctors);

    // `__main_void` is either the application's zero-argument `__main_void`
    // or the libc routine which obtains the command-line arguments and calls
    // `__main_argv_argc`. The EXECUTABLE bound it, so interposition by a
    // program-defined `__main_void` (rustc emits one) is preserved.
    struct main_call m = { main_void, 0 };
    guarded(call_main, &m);
    int r = m.result;

    // Call atexit functions, destructors, stdio cleanup, etc.
    guarded(call_void, (void *)__wasm_call_dtors);

    // If main exited successfully, just return, otherwise call
    // `__wasi_proc_exit`.
    if (r != 0) {
        __wasi_proc_exit2(r);

        // This case is only reachable with the setjmp/longjmp-based vfork.
        // If control ever returns here, it means the child continued
        // execution past the function calling vfork without an intervening
        // proc_exec or exit/_Exit, violating the required vfork semantics.
        // Such a state is undefined behaviour, so this path is correctly
        // marked unreachable.
        __builtin_unreachable();
    }
}
