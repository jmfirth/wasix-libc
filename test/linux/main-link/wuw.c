/* --wrap=foo with foo defined nowhere, and weak references to __real_foo of two signatures (wfw.c, wuw2.c): each
   is null, and the link makes a valid program. */
#include <stdio.h>
__attribute__((weak)) int foo(int);
int main(void) { printf("foo=%s\n", foo ? "set" : "null"); if (foo) printf("ret=%d\n", foo(3)); return 0; }
