/*
 * firebox#B16 L5 (#R5H): prctl, for the operations that are true here.
 *
 * Linux reports an operation it does not support with EINVAL (that is how a
 * program learns an older kernel lacks one), so every operation below that
 * the substrate cannot honour is EINVAL:
 *
 *   PR_GET_NAME  the name the host keeps for the process, /proc/self/comm.
 *                No thread can be renamed (PR_SET_NAME below), and Linux
 *                threads inherit their creator's name, so this is every
 *                thread's name.
 *   PR_SET_NAME  the host has no import to rename a task; setting the name it
 *                already has succeeds, any other is EINVAL.
 *   PR_GET_PDEATHSIG  0: no parent-death signal can be set (below).
 *   PR_SET_PDEATHSIG  delivering a signal on parent exit needs the host;
 *                clearing it (0) is the true no-op, any signal is EINVAL.
 *
 * Arguments are read only as far as the operation uses them (fbx_variadic.h:
 * prctl's are unsigned long), so a caller passing fewer is well defined.
 */
#include <sys/prctl.h>
#include <stdarg.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>

int __fbx_task_name(char name[16])
{
	char b[64];
	int fd = open("/proc/self/comm", O_RDONLY | O_CLOEXEC);
	if (fd < 0) {
		errno = EINVAL;
		return -1;
	}
	ssize_t n = read(fd, b, sizeof b - 1);
	close(fd);
	if (n <= 0) {
		errno = EINVAL;
		return -1;
	}
	if (b[n - 1] == '\n') n--;
	if (n > 15) n = 15;
	memcpy(name, b, n);
	name[n] = 0;
	return 0;
}

int prctl(int op, ...)
{
	va_list ap;
	unsigned long a2 = 0;
	char cur[16];
	switch (op) {
	case PR_GET_NAME:
	case PR_SET_NAME:
	case PR_GET_PDEATHSIG:
	case PR_SET_PDEATHSIG:
		va_start(ap, op);
		a2 = va_arg(ap, unsigned long);
		va_end(ap);
	}
	switch (op) {
	case PR_GET_NAME:
		if (__fbx_task_name(cur)) return -1;
		memcpy((char *)a2, cur, 16);
		return 0;
	case PR_SET_NAME:
		if (__fbx_task_name(cur)) return -1;
		if (!strncmp((const char *)a2, cur, 15)) return 0;
		break;
	case PR_GET_PDEATHSIG:
		*(int *)a2 = 0;
		return 0;
	case PR_SET_PDEATHSIG:
		if (a2 == 0) return 0;
		break;
	}
	errno = EINVAL;
	return -1;
}
