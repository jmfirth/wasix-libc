#include <termios.h>
#include <wasi/libc.h>
#ifdef __wasilibc_unmodified_upstream // the host has a call for the terminal instead of an ioctl
#include <sys/ioctl.h>
#include "syscall.h"
#else
#include <errno.h>
#include <wasi/api.h>
#include <string.h>
#endif

int tcsetwinsize(int fd, const struct winsize *wsz)
{
#ifdef __wasilibc_unmodified_upstream
	return syscall(SYS_ioctl, fd, TIOCSWINSZ, wsz);
#else
	__wasi_tty_t tty;
	int r = __wasilibc_tty_get_for_fd(fd, &tty);
	if (r != 0) {
		errno = __wasilibc_errno_from_wasi(r);
		return -1;
	}

	tty.cols = wsz->ws_col;
	tty.rows = wsz->ws_row;
	tty.width = wsz->ws_xpixel;
	tty.height = wsz->ws_ypixel;

	r = __wasi_tty_set(&tty);
	if (r != 0) {
		errno = __wasilibc_errno_from_wasi(r);
		return -1;
	}

	return 0;
#endif
}
