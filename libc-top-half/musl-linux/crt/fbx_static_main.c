/* firebox#J38: the start path's last resort for `main`, a member of the
 * linux family's static libc.a only (never of the shared provider, which
 * imports __main_argc_argv from the main module).
 *
 * Linux's crt1 references `main`, so an archive member that defines main is
 * extracted exactly when the program has none. On wasm the two shapes of main
 * have no name in common: clang names main(int, char **) __main_argc_argv and
 * nothing else, and main(void) main, __main_void and __original_main. The
 * start file's weak __main_void bridge (crt1-command.c, #EEA) references
 * __main_argc_argv, which settles every shape but one: an archive's main(void)
 * in a program that defines no main (libssh2's librunner.a, bison's -ly) is
 * never extracted, and the link failed "undefined symbol: main".
 *
 * libc.a is the driver's last input before compiler-rt, so this member is
 * extracted only when __main_argc_argv is still undefined after every input
 * of the program. Its reference to `main` then extracts the archive member
 * that defines it (wasm-ld, like lld, extracts from an archive it has already
 * passed). That member's strong __main_void replaces the bridge, and _start
 * calls it directly; this definition is not called. A program's own
 * main(void) extracts it too (it defines no __main_argc_argv), and the
 * driver's --export-if-defined=__main_argc_argv keeps and exports it, so such
 * a -static main carries this function and that export unused (389 bytes,
 * MEASURED at wasm32); a dynamic link has no such member. It is called only for a
 * `main` with no __main_void (one not compiled by clang from C), which it
 * calls as Linux's crt1 does, with argc and argv. With no main anywhere the
 * reference fails the link "undefined symbol: main", as on Linux.
 *
 * Weak, so a definition from any later input wins. A dynamic link gets the
 * same resolution from the loader stub (musl-linux/Makefile, FBX_SYS_STUB).
 *
 * The asm label is the plain symbol `main`: declared as `main`, clang would
 * rename it to __main_argc_argv. A main(void) defines `main` with exactly
 * this signature, (int, char **) -> int, at both widths (LLVM's
 * WebAssemblyFixFunctionBitcasts wrapper around __original_main). */
extern int __fbx_program_main(int, char **) __asm__("main");

__attribute__((__weak__))
int __main_argc_argv(int argc, char **argv) {
    return __fbx_program_main(argc, argv);
}
