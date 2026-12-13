/* A weak __real_foo of another signature than wfw.c's (wuw.c). */
#include <stdio.h>
__attribute__((weak)) void __real_foo(void);
__attribute__((constructor)) static void k(void) {
  printf("ctor real-void=%s ", __real_foo ? "set" : "null");
  if (__real_foo) __real_foo();
}
