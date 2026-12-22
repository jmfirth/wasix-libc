#ifndef __wasilibc___header_sys_ioctl_h
#define __wasilibc___header_sys_ioctl_h

#define FIONREAD 1
#define FIONBIO 2

#define TIOCGWINSZ 0x101
#define TIOCSWINSZ 0x102

/* Linux terminal-control requests forwarded by the WASIX fd_ioctl seam. */
#define TCGETS 0x5401
#define TCSETS 0x5402
#define TCSETSW 0x5403
#define TCSETSF 0x5404
#define TCSBRK 0x5409
#define TCXONC 0x540a
#define TCFLSH 0x540b
#define TIOCSCTTY 0x540e
#define TIOCGPGRP 0x540f
#define TIOCSPGRP 0x5410
#define TIOCGSID 0x5429

#ifdef __cplusplus
extern "C" {
#endif

/* MUSL includes these defines */
#define __NEED_struct_winsize
#include <bits/alltypes.h>
#include <bits/ioctl.h>
/* glibc also includes this one */
#include <sys/ttydefaults.h>

int ioctl(int, int, ...);

#ifdef __cplusplus
}
#endif

#endif
