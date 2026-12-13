/* A main(void) with no effects: the optimiser may know its result and delete the call to it. */
#include <stdio.h>
__attribute__((constructor)) static void ctor(void) { puts("ov0"); }
int main(void) { return 0; }
