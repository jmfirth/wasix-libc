#include <termios.h>
#include <sys/ioctl.h>

/* firebox#M2Q, firebox#HMM -- both families, as in musl: the runtime answers
 * the terminal's ioctls with all of its settings. */
int tcgetattr(int fd, struct termios *tio)
{
	if (ioctl(fd, TCGETS, tio))
		return -1;
	return 0;
}
