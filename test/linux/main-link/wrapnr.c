/* --wrap=main in a program with no main: __wrap_main never calls __real_main. */
#include <stdio.h>
int __wrap_main(int c, char **v) { puts("wrap-main-noreal"); return 0; }
