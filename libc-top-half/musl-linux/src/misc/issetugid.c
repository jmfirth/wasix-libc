/*
 * firebox#B16 L5 (#R5H): issetugid reports whether the program was started
 * set-user-ID, set-group-ID or with file capabilities (Linux's AT_SECURE).
 * Firebox's exec has no such mode: proc_exec runs a module with the caller's
 * credentials, always. So the answer is 0, and it is true. (musl reads
 * libc.secure, which this tree's struct __libc does not carry.)
 */
#define _BSD_SOURCE
#include <unistd.h>

int issetugid(void)
{
	return 0;
}
