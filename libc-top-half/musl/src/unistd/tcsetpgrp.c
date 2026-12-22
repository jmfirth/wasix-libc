#include <unistd.h>
#include <termios.h>
#include <sys/ioctl.h>

/* firebox#M2Q -- the runtime holds the terminal's foreground group, so every
 * process sees it and a key reaches it. Both families, as in musl. */
int tcsetpgrp(int fd, pid_t pgrp)
{
	int pgrp_int = pgrp;
	return ioctl(fd, TIOCSPGRP, &pgrp_int);
}
