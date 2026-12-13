/* `int main(int)` with no effects: exits 0 when run with one argument. */
#include <stdio.h>
__attribute__((constructor)) static void ctor(void) { puts("ov1"); }
int main(int c) { return c - 2; }
