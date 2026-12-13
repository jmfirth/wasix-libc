/* Calls foo through a prototype that differs from its definition's: the call still reaches __wrap_foo. */
#include <stdio.h>
void foo(int);
int main(void) { foo(3); puts("after"); return 0; }
