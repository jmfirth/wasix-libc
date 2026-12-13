/* The program's own accessor of environ under libc's name (as in bitcode, built -flto): on Firebox
   the linker calls it to pass a __wrap_main its envp; on Linux it is an unused function. */
extern char **environ;
char **__wasilibc_get_environ(void) { return environ; }
