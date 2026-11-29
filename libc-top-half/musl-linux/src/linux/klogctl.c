/*
 * firebox#B16 L5 (#R5H): there is no kernel log buffer a process may read.
 * Linux with dmesg_restrict=1 (and every default container) refuses every
 * syslog(2) action, the no-op OPEN and CLOSE included, before validating the
 * action: EPERM.
 */
#include <sys/klog.h>
#include <errno.h>

int klogctl(int type, char *buf, int len)
{
	errno = EPERM;
	return -1;
}
