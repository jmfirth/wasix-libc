/*
 * firebox#B16 L5 (#R5H): every Firebox process runs in the PER_LINUX
 * execution domain and nothing can change that: the flags that matter
 * (UNAME26, PER_LINUX32, ADDR_NO_RANDOMIZE, READ_IMPLIES_EXEC, ...) are
 * inherited across execve on Linux, and setarch(8) sets them only so the
 * program it execs runs with them, which a libc-held value cannot provide.
 * So the query (0xffffffff) answers PER_LINUX, setting the domain it already
 * has succeeds and returns it, and any other persona fails EINVAL, the
 * personality(2) errno for "the kernel was unable to change the execution
 * domain".
 */
#include <sys/personality.h>
#include <errno.h>

int personality(unsigned long persona)
{
	if (persona == 0xffffffffUL || persona == PER_LINUX) return PER_LINUX;
	errno = EINVAL;
	return -1;
}
