/* void main(void) with no effects: the optimiser may delete the call to it. */
#include <stdio.h>
__attribute__((constructor)) static void ctor(void) { puts("ovt"); }
void main(void) { }
