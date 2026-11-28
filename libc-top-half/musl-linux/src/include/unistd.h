#ifndef UNISTD_H
#define UNISTD_H

#include "../../include/unistd.h"

/* firebox#B16 L4b: musl 1.2.6's wrapper plus firebox's delta to it
 * (libc-top-half/musl/src/include/unistd.h), which the shared sources are
 * written against: environ is initialized lazily through
 * __wasilibc_environ, __execvpe carries use_path, and __isatty is the
 * strong name isatty aliases. Internal declarations only; the installed
 * <unistd.h> is musl's. */
#include <stdint.h>
#include "wasi/libc-environ.h"

hidden int __dup3(int, int, int);
hidden int __mkostemps(char *, int, int);
hidden int __execvpe(const char *path, char *const argv[], char *const envp[], uint8_t use_path);
int __isatty(int);
hidden off_t __lseek(int, off_t, int);

#endif
