#include <unistd.h>
#include <errno.h>
#include <string.h>
#include <stdlib.h>
#include "lock.h"
#include <wasi/libc.h>

char *__wasilibc_cwd = "/";

#ifdef _REENTRANT
#include <signal.h>
/* A leaf lock, taken by _Fork across the copy (_Fork.c, copy_locks, has the
 * rule): a holder only reads or replaces the mirror. It allocates nothing, and
 * the application signals are blocked, so a handler that resolves a pathname or
 * forks does not wait for the thread it interrupted. The saved mask is the
 * holder's. */
static volatile int lock[1];
__attribute__((__visibility__("hidden")))
volatile int *const __wasilibc_cwd_lockptr = lock;
static sigset_t lock_sigs;
static int lock_saved;
void __wasilibc_cwd_lock(void)
{
    sigset_t app, old;
    sigfillset(&app);
    const int saved = pthread_sigmask(SIG_BLOCK, &app, &old) == 0;
    LOCK(lock);
    lock_sigs = old;
    lock_saved = saved;
}
void __wasilibc_cwd_unlock(void)
{
    const sigset_t old = lock_sigs;
    const int saved = lock_saved;
    UNLOCK(lock);
    if (saved) pthread_sigmask(SIG_SETMASK, &old, NULL);
}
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
    /* A NULL buffer is allocated outside the lock, for the length last seen. */
    char *own = NULL;
    if (!buf) size = 0;
    __wasilibc_cwd_lock();
    size_t need = strlen(__wasilibc_cwd) + 1;
    while (!buf && size < need) {
        __wasilibc_cwd_unlock();
        free(own);
        size = need;
        own = malloc(size);
        if (!own) {
            errno = ENOMEM;
            return NULL;
        }
        __wasilibc_cwd_lock();
        need = strlen(__wasilibc_cwd) + 1;
    }
    char *dst = buf ? buf : own;
    if (size >= need)
        memcpy(dst, __wasilibc_cwd, need);
    __wasilibc_cwd_unlock();
    if (size < need) {
        errno = ERANGE;
        return NULL;
    }
    return dst;
}
