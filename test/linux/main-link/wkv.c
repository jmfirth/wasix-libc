/* A weak wk of another signature than wkm.c's. */
__attribute__((weak)) void wk(void);
void *wkv_addr(void) { return (void *)wk; }
int wkv_call(void) {
  if (wk) {
    wk();
    return 1;
  }
  return 0;
}
