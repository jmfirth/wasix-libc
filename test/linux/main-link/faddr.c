/* &foo under --wrap=foo is __wrap_foo's address, one address whatever each TU declared (fad2.c). */
#include <stdio.h>
int foo(int);
int __wrap_foo(int);
void *addr2(void);
int main(void) {
  printf("addr-a1-a2=%d,a2-wrap=%d\n", (void *)foo == addr2(), addr2() == (void *)__wrap_foo);
  return 0;
}
