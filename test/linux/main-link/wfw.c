/* --wrap=foo's wrapper, with a weak __real_foo (wuw.c). */
#include <stdio.h>
__attribute__((weak)) int __real_foo(int);
int __wrap_foo(int a) { printf("wrap-foo real=%s\n", __real_foo ? "set" : "null"); return __real_foo ? __real_foo(a) + 100 : -1; }
