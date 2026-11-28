#include <wasi/api.h>
#include <pthread.h>
#include <errno.h>
#include <unistd.h>
#include <wasi/libc.h>
#ifdef __linux__
#include <sys/random.h>
#endif

ssize_t getrandom(void *buf, size_t buflen, unsigned flags) {
#ifdef __linux__
    /* firebox#B16 L5f: the kernel's argument checks (drivers/char/random.c),
     * which syscall(SYS_getrandom) reaches too. An unknown flag, or
     * GRND_INSECURE with GRND_RANDOM, is EINVAL, never a filled buffer; a
     * request is capped at MAX_RW_COUNT (riscv's 4 KiB page), so a caller
     * sees the same short count. The host pool never blocks, so
     * GRND_NONBLOCK and GRND_RANDOM change nothing else. */
    if (flags & ~(unsigned)(GRND_NONBLOCK | GRND_RANDOM | GRND_INSECURE)) {
        errno = EINVAL;
        return -1;
    }
    if ((flags & (GRND_INSECURE | GRND_RANDOM)) == (GRND_INSECURE | GRND_RANDOM)) {
        errno = EINVAL;
        return -1;
    }
    if (buflen > 0x7ffff000UL)
        buflen = 0x7ffff000UL;
#endif
    int cs;
    pthread_setcancelstate(PTHREAD_CANCEL_DISABLE, &cs);
    int r = __wasi_random_get(buf, buflen);
    pthread_setcancelstate(cs, 0);

    if (r != 0) {
        errno = __wasilibc_errno_from_wasi(r);
        return -1;
    }

    return buflen;
}
