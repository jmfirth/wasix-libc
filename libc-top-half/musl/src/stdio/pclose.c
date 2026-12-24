#include "stdio_impl.h"
#include <errno.h>
#include <unistd.h>
#ifndef __wasilibc_unmodified_upstream
#include <sys/wait.h>
#endif

int pclose(FILE *f)
{
	int status, r;
	pid_t pid = f->pipe_pid;
	fclose(f);
#ifdef __wasilibc_unmodified_upstream
	while ((r=__sys_wait4(pid, &status, 0, 0)) == -EINTR);
	if (r<0) return __syscall_ret(r);
#else
	while((r=waitpid(pid, &status, 0))<0 && errno==EINTR);
#ifdef __linux__
	/* firebox#2XE: -1 with errno set, as upstream's __syscall_ret and
	 * POSIX say. A positive errno reads as a wait status: ECHILD (10)
	 * under SIGCHLD=SIG_IGN looked like "killed by signal 10". */
	if (r<0) return -1;
#else
	if (r<0) return errno;
#endif
#endif
	return status;
}
