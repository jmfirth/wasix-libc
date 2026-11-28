/* firebox#B16 L4b false-success suite: resolves fs_a_global only through the
 * global scope libfs_a.so joined with RTLD_GLOBAL (it does not NEED it). */
int fs_a_global(void);
int fs_b_calls_a(void) { return fs_a_global(); }
