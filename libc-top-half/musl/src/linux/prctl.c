/*
 * firebox#DBN: prctl(2) for the legacy family, over the runtime's proc_prctl
 * import (Linux operation numbers, Linux argument checks). The runtime owns
 * PR_SET/GET_PDEATHSIG, PR_SET/GET_DUMPABLE, PR_SET/GET_CHILD_SUBREAPER and
 * PR_SET/GET_NO_NEW_PRIVS, and answers EINVAL to any other operation, which is
 * how Linux reports an operation it does not support.
 *
 * Arguments are read only as far as the operation uses them, as unsigned long
 * (the documented prototype). A SET whose one argument is a number keeps its
 * low 32 bits: a caller writing an int literal leaves padding above it in a
 * wasm64 variadic buffer, and the int is always the low half. NO_NEW_PRIVS
 * reads all four, as musl does; on wasm64 a caller writing int literals for
 * arg2..arg5 is misread (the open row in musl-linux's fbx_variadic.h).
 */
#include <sys/prctl.h>
#include <stdarg.h>
#include <stdint.h>
#include <errno.h>
#include <wasi/api_firebox.h>
#include <wasi/libc.h>

int prctl(int op, ...)
{
	unsigned long x[4] = {0, 0, 0, 0};
	int i, n = 1;
	int32_t ret = 0;
	va_list ap;
	if (op == PR_SET_NO_NEW_PRIVS || op == PR_GET_NO_NEW_PRIVS) n = 4;
	va_start(ap, op);
	for (i = 0; i < n; i++) x[i] = va_arg(ap, unsigned long);
	va_end(ap);
	if (op == PR_SET_PDEATHSIG || op == PR_SET_DUMPABLE || op == PR_SET_CHILD_SUBREAPER)
		x[0] = (uint32_t)x[0];
	__wasi_errno_t err = __wasix_proc_prctl((uint32_t)op, x[0], x[1], x[2], x[3], &ret);
	if (err != __WASI_ERRNO_SUCCESS) {
		errno = __wasilibc_errno_from_wasi(err);
		return -1;
	}
	return ret;
}
