/* `int main(int)` that calls main again by name, through callm.c. */
#include <stdio.h>
int call_main_again(void);
static int depth;
int main(int c) { printf("strong-one-arg=%d\n", c); if (!depth++) call_main_again(); return 0; }
