#include <unistd.h>
#include <errno.h>
#include <string.h>
#include <stdlib.h>
#include "lock.h"
#include <wasi/libc.h>

char *__wasilibc_cwd = "/";

#ifdef _REENTRANT
static volatile int lock[1];
void __wasilibc_cwd_lock(void) { LOCK(lock); }
void __wasilibc_cwd_unlock(void) { UNLOCK(lock); }
#else
#define __wasilibc_cwd_lock() (void)0
#define __wasilibc_cwd_unlock() (void)0
#endif

#ifdef __linux__
#include <limits.h>

/*
 * firebox#XSS — the Linux family takes musl's getcwd argument rules
 * (src/unistd/getcwd.c), which are the kernel's plus the NULL extension:
 * - a caller buffer of size 0 is EINVAL (Linux's getcwd(2)), not ERANGE;
 * - a NULL buffer is allocated at the size the cwd needs, whatever `size`
 *   says. The legacy body passed `NULL, size` to the host for any nonzero
 *   size, which refused it EINVAL (gnulib test-getcwd-lgpl).
 * The cwd is read into a PATH_MAX stack buffer and duplicated, as musl does,
 * so a concurrent chdir between a size query and the read cannot fail it.
 */
char *getcwd(char *buf, size_t size)
{
    char tmp[buf ? 1 : PATH_MAX];
    if (!buf) {
        buf = tmp;
        size = sizeof tmp;
    } else if (!size) {
        errno = EINVAL;
        return NULL;
    }
    __wasi_pointersize_t bufsize = size;
    __wasi_errno_t error = __wasi_getcwd((uint8_t *)buf, &bufsize);
    if (error != 0) {
        errno = __wasilibc_errno_from_wasi(error);
        return NULL;
    }
    return buf == tmp ? strdup(buf) : buf;
}
#else
char *getcwd(char *buf, size_t size)
{
    __wasi_pointersize_t bufsize = size;
    __wasi_errno_t error = __wasi_getcwd((uint8_t *)buf, &bufsize);
    if (error == __WASI_ERRNO_RANGE && buf == NULL) {
        buf = (char *)__libc_malloc(bufsize);
        if (buf == NULL) {
            return NULL;
        }
        error = __wasi_getcwd((uint8_t *)buf, &bufsize);
    }
    
    if (error != 0) {
      errno = __wasilibc_errno_from_wasi(error);
      return NULL;
    }
    return buf;
}
#endif

char *getcwd_legacy(char *buf, size_t size)
{
    __wasilibc_cwd_lock();
    if (!buf) {
        buf = strdup(__wasilibc_cwd);
        if (!buf) {
            errno = ENOMEM;
            __wasilibc_cwd_unlock();
            return NULL;
        }
    } else {
        size_t len = strlen(__wasilibc_cwd);
        if (size < len + 1) {
            errno = ERANGE;
            __wasilibc_cwd_unlock();
            return NULL;
        }
        strcpy(buf, __wasilibc_cwd);
    }
    __wasilibc_cwd_unlock();
    return buf;
}