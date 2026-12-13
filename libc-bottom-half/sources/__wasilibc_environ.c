#include <wasi/libc-environ.h>

extern char **__wasilibc_environ;

// See the comments in libc-environ.h.
//
// Firebox Linux (firebox#J38): wasm-ld calls this function BY NAME, with this
// signature (char **(void)), to pass a program's main its envp where the
// caller does not (lld/wasm/SymbolTable.cpp, envpProvider): the adapters it
// writes under --wrap=main and for a shared library's exported main. Renaming
// it, or changing its signature, makes those links fail where the start file
// is linked and pass a NULL envp where it is not.
char **__wasilibc_get_environ(void) {
    // Perform lazy initialization if needed.
    __wasilibc_ensure_environ();

    // Return `environ`. Use the `__wasilibc_`-prefixed name so that we don't
    // pull in the `environ` symbol directly, which would lead to eager
    // initialization being done instead.
    return __wasilibc_environ;
}
