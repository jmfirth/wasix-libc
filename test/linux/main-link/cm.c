/* `char main(void)`, which clang gives no __main_argc_argv. */
#include <stdio.h>
char main(void) { puts("char-main"); return 0; }
