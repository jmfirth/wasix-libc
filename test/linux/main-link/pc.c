/* A strong main(argc, argv) that calls main(7) by name through callm.c, once. */
#include <stdio.h>
int call_main_again(void);
int main(int c, char **v) { static int d; printf("argc=%d\n", c); if (!d++) call_main_again(); return 0; }
