// firebox#CTX — `_start` is a STUB. It carries no libc behaviour.
//
// crt1 is linked into every executable, so for a PIC thin main whatever it
// contains is frozen into the consumer's bytes and can only be fixed by a
// relink (#R0A needed exactly that). The startup sequence therefore lives in
// libc (`__wasilibc_start_main`, libc-bottom-half/sources/__wasilibc_start_main.c)
// — imported from the shared provider by a thin main, pulled from libc.a by a
// static one — and `_start` passes it the only two things the executable alone
// owns: its linker-synthesized `__wasm_call_ctors`, and the `__main_void` it
// resolved at link time (the program's own, or libc's argv wrapper).
extern void __wasm_call_ctors(void);
extern int __main_void(void);
extern void __wasilibc_start_main(void (*call_ctors)(void), int (*main_void)(void));

#ifdef __FBX_LINUX_STATIC_CRT
// Static mains lack a provider NEEDED entry. The host reads this export for
// identity, including when the main was linked directly with wasm-ld.
__attribute__((export_name("__fbx_linux_static")))
void __fbx_linux_static(void) {}
#endif

#ifdef __linux__
// firebox#EEA — the linux family's `__main_void` bridge (a main(int, char **)
// compiles to `__main_argc_argv`; this marshals argv and calls it) is defined
// HERE, weakly, as legacy's libc.a defines it ahead of the program's inputs.
// The start file's reference is then resolved inside the toolchain's own
// files, and a program with a two-argument main never pulls a main(void)
// member out of an archive (libssh2's librunner.a): on Linux crt1 references
// `main`, which the program's own object already defines. Before this, the
// only definition was the shared provider's, which wasm-ld reaches after the
// user's archives. A main(void) program defines `__main_void` strongly and
// replaces this one. The bridge is the provider's own source, so the two
// cannot diverge.
#include "../sources/__main_void.c"

// firebox#J38 — the mark of the linux family's start file. Linux's crt1
// references `main`; this one references `__main_argc_argv`, which clang
// defines for the C mains it compiles. wasm-ld, finding this mark among its
// inputs, resolves the two names as Linux resolves its one: a main that
// defines only `main` (Rust's #![no_main], assembly) gets a
// `__main_argc_argv` that calls it, and a weak main loses to a strong one of
// another shape (lld/wasm SymbolTable::isProgramMainLink). Keying that on the
// start file covers every way a family program is linked, by cc, rustc, or
// wasm-ld under any name, with nothing on the command line. Hidden: it is
// read at link time only, never exported, and never referenced.
__attribute__((visibility("hidden"))) const char __fbx_linux_crt1 = 1;
#endif

__attribute__((export_name("_start")))
void _start(void) {
    __wasilibc_start_main(__wasm_call_ctors, __main_void);
}
