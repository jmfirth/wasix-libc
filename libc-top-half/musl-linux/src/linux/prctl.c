/*
 * firebox#B16 L5 (#R5H), firebox#DBN: prctl.
 *
 * The runtime owns PR_SET/GET_PDEATHSIG, PR_SET/GET_DUMPABLE,
 * PR_SET/GET_CHILD_SUBREAPER and PR_SET/GET_NO_NEW_PRIVS (the proc_prctl
 * import, Linux operation numbers and argument checks) and answers EINVAL to
 * any operation it does not own, which is how Linux reports an operation it
 * does not support. Every operation goes to it except the two below:
 *
 *   PR_GET_NAME  the name the host keeps for the process, /proc/self/comm.
 *                No thread can be renamed (PR_SET_NAME below), and Linux
 *                threads inherit their creator's name, so this is every
 *                thread's name.
 *   PR_SET_NAME  the host has no import to rename a task; setting the name it
 *                already has succeeds, any other is EINVAL.
 *
 * Arguments are read only as far as the operation uses them, as unsigned long
 * (fbx_variadic.h: prctl's are unsigned long). A SET whose one argument is a
 * number keeps its low 32 bits: a caller writing an int literal leaves padding
 * above it in a wasm64 variadic buffer, and the int is always the low half.
 * NO_NEW_PRIVS reads all four (the open prctl row in fbx_variadic.h).
 */
#include <sys/prctl.h>
#include <stdarg.h>
#include <stdint.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <wasi/api_firebox.h>
#include <wasi/libc.h>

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
	unsigned long x[4] = {0, 0, 0, 0};
	int i, n = 1;
	int32_t ret = 0;
	char cur[16];
	if (op == PR_SET_NO_NEW_PRIVS || op == PR_GET_NO_NEW_PRIVS) n = 4;
	va_start(ap, op);
	for (i = 0; i < n; i++) x[i] = va_arg(ap, unsigned long);
	va_end(ap);
	switch (op) {
	case PR_GET_NAME:
		if (__fbx_task_name(cur)) return -1;
		memcpy((char *)x[0], cur, 16);
		return 0;
	case PR_SET_NAME:
		if (__fbx_task_name(cur)) return -1;
		if (!strncmp((const char *)x[0], cur, 15)) return 0;
		errno = EINVAL;
		return -1;
	case PR_SET_PDEATHSIG:
	case PR_SET_DUMPABLE:
	case PR_SET_CHILD_SUBREAPER:
		x[0] = (uint32_t)x[0];
		break;
	}
	__wasi_errno_t err = __wasix_proc_prctl((uint32_t)op, x[0], x[1], x[2], x[3], &ret);
	if (err != __WASI_ERRNO_SUCCESS) {
		errno = __wasilibc_errno_from_wasi(err);
		return -1;
	}
	return ret;
}
