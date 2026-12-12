/* -nostartfiles: the program is its own entry, and no start file asks for main. */
#include <unistd.h>
__attribute__((export_name("_start"))) void _start(void) { write(1, "nostart\n", 8); _exit(0); }
