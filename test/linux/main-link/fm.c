/* foreign-main for the Linux oracle: the symbol `main` with main(argc, argv)'s
 * type, as Rust's #![no_main] with #[no_mangle] extern "C" fn main and
 * assembly define it. On wasm the row uses fm.ll instead: clang compiles
 * this asm-labelled function as main, and gives it the #J38 thunk. */
#include <stdio.h>
int foreign_main(int argc, char **argv) __asm__("main");
int foreign_main(int argc, char **argv) { printf("foreign-main=%d\n", argc); return 0; }
