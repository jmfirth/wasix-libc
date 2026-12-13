/* A weak main(int, char **) that calls a function through a TU-local alias. */
#include <stdio.h>
int shared_fn(void) { puts("shared-fn"); return 0; }
static int run(void) __attribute__((alias("shared_fn")));
__attribute__((weak)) int main(int c, char **v) { puts("rl1-weak-main"); return run(); }
