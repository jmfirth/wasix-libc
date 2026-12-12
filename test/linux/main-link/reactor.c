/* A reactor: no entry point and no main, one exported function (wasm only). */
int libfn(int x) { return x + 1; }
