/* A strong `char main(void)` that calls rl1.c's shared_fn by name. */
#include <stdio.h>
int shared_fn(void);
char main(void) { puts("rl2-char-main"); return shared_fn(); }
