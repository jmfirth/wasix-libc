/* --wrap=wk's wrapper (wkm.c), with a weak __real_wk: wk is defined nowhere. */
__attribute__((weak)) int __real_wk(int);
int __wrap_wk(int a) { return __real_wk ? __real_wk(a) + 100 : -1; }
