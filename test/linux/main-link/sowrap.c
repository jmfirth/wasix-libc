/* A shared library built with --wrap=main beside its own main(void) (pv.c): its call to main(void) reaches
   __wrap_main(argc, argv), whose __real_main is main. */
#include <stdio.h>
int __real_main(int, char **);
int __wrap_main(int c, char **v) { puts("so-wrap-main"); return __real_main(c, v); }
int main(void);
int so_call_main(void) { return main(); }
