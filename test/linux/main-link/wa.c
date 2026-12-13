/* A weak main(argc, argv): the program's main unless a strong one is linked, or a weak one first. */
#include <stdio.h>
__attribute__((weak)) int main(int c, char **v) { printf("weak-main-argc=%d\n", c); return 0; }
