/* A main no C front end named: the symbol `main` with main(argc, argv)'s
 * type, as Rust's #![no_main] with #[no_mangle] extern "C" fn main and
 * assembly define it. The asm label keeps clang from treating it as main. */
#include <stdio.h>
int foreign_main(int argc, char **argv) __asm__("main");
int foreign_main(int argc, char **argv) { printf("foreign-main=%d\n", argc); return 0; }
