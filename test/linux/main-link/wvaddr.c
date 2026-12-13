/* A weak main(void) whose address is taken through its own prototype: &main is the program's main. */
#include <stdio.h>
__attribute__((weak)) int main(void) { puts("weak-main-void"); return 0; }
int (*volatile mainptr)(void) = main;
__attribute__((used)) int use_main(void) { return mainptr(); }
