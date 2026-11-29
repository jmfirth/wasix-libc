/*
 * firebox#B16 L5 (#R5H): a wasm process cannot be traced: there is no
 * register file to read and no host debugger interface. This is Linux's
 * answer when ptrace is administratively disabled (Yama ptrace_scope 3, or a
 * container seccomp profile): EPERM for every request, PTRACE_TRACEME
 * included. No argument is read (fbx_variadic.h: pid, addr, data), so a
 * caller passing fewer is still well defined.
 */
#include <sys/ptrace.h>
#include <errno.h>

long ptrace(int req, ...)
{
	errno = EPERM;
	return -1;
}
