/* `int main()`, unprototyped, with no effects. */
#include <stdio.h>
__attribute__((constructor)) static void ctor(void) { puts("ovk"); }
int main() { return 0; }
