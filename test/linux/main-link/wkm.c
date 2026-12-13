/* Weak references to wk of two signatures (here and wkv.c), wk defined nowhere: each is null and the program links,
   as on Linux. Under --wrap=wk (wkw.c) both reach __wrap_wk. */
#include <stdio.h>
__attribute__((weak)) int wk(int);
void *wkv_addr(void);
int wkv_call(void);
int main(void) {
  printf("wk=%s,wkv=%s,same=%d", wk ? "set" : "null", wkv_addr() ? "set" : "null", (void *)wk == wkv_addr());
  if (wk) printf(",wk3=%d", wk(3));
  printf(",wkvcall=%d\n", wkv_call());
  return 0;
}
