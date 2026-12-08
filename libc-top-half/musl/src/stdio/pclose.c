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
#ifdef __linux__
	/* firebox#2XE: popen() closes every popen stream on the open-file list
	 * in its child, under the list lock. fclose() closes the descriptor
	 * before it unlinks the FILE, so a concurrent popen could find this
	 * stream with its fd already closed, and the number already reused for
	 * its own pipe: its close action then closed its own child end, and
	 * posix_spawn failed EBADF. Upstream musl has this race (MEASURED on
	 * Alpine abbc135a7d39: 1756 of 12000 popens EBADF with four threads
	 * in popen/pclose); glibc does not (0 of 12000 on Debian 37e6c80085f8).
	 * Taking the stream off popen's list under the same lock, before its
	 * fd closes, removes the window. Linux family only.
	 *
	 * Flush first, as glibc's pclose does: for a "w" stream the flush can
	 * block until the child drains the pipe, and a stream already off the
	 * list with its fd still open (and not FD_CLOEXEC) would leak that
	 * write end into a concurrent popen's child, so the first child never
	 * sees EOF. The fclose below then has nothing left to flush. */
	fflush(f);
	__ofl_lock();
	f->pipe_pid = 0;
	__ofl_unlock();
#endif
	fclose(f);
#ifdef __wasilibc_unmodified_upstream
	while ((r=__syscall(SYS_wait4, pid, &status, 0, 0)) == -EINTR);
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
