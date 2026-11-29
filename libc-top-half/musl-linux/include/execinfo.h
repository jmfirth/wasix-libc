#ifndef _EXECINFO_H
#define _EXECINFO_H

/* firebox#B16 L5 (#R5H): glibc's <execinfo.h> interface (musl has none;
 * Alpine ships it in libexecinfo). See src/misc/execinfo.c: backtrace()
 * captures 0 frames on wasm. */

#ifdef __cplusplus
extern "C" {
#endif

int backtrace(void **, int);
char **backtrace_symbols(void *const *, int);
void backtrace_symbols_fd(void *const *, int, int);

#ifdef __cplusplus
}
#endif

#endif
