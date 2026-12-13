/* --wrap=main: crt1's reference to main reaches __wrap_main, which calls the program's main as __real_main. */
#include <stdio.h>
int __real_main(int, char **);
int __wrap_main(int c, char **v) { puts("wrap-main"); return __real_main(c, v); }
