/* --wrap=foo's wrapper, which calls the real foo. */
#include <stdio.h>
int __real_foo(int);
int __wrap_foo(int a) { printf("wrap-foo=%d\n", a); return __real_foo(a) + 100; }
