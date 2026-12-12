/* A weak main(void): the program's main unless a strong one is linked. */
#include <stdio.h>
__attribute__((weak)) int main(void) { puts("weak-main-void"); return 0; }
