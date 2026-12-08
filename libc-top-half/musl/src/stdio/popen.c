#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <string.h>
#include <spawn.h>
#include "stdio_impl.h"
#include "syscall.h"

#ifndef __wasilibc_unmodified_upstream
#define __environ __wasilibc_environ
#endif
extern char **__environ;

FILE *popen(const char *cmd, const char *mode)
{
	int p[2], op, e;
	pid_t pid;
	FILE *f;
	posix_spawn_file_actions_t fa;

#ifndef __wasilibc_unmodified_upstream
	__wasilibc_ensure_environ();
#endif

	if (*mode == 'r') {
		op = 0;
	} else if (*mode == 'w') {
		op = 1;
	} else {
		errno = EINVAL;
		return 0;
	}
	
	if (pipe2(p, O_CLOEXEC)) return NULL;
	f = fdopen(p[op], mode);
	if (!f) {
#ifdef __wasilibc_unmodified_upstream
		__syscall(SYS_close, p[0]);
		__syscall(SYS_close, p[1]);
#else
		close(p[0]);
		close(p[1]);
#endif
		return NULL;
	}
#ifndef __linux__
	FLOCK(f);
#endif

	/* If the child's end of the pipe happens to already be on the final
	 * fd number to which it will be assigned (either 0 or 1), it must
	 * be moved to a different fd. Otherwise, there is no safe way to
	 * remove the close-on-exec flag in the child without also creating
	 * a file descriptor leak race condition in the parent. */
	if (p[1-op] == 1-op) {
		int tmp = fcntl(1-op, F_DUPFD_CLOEXEC, 0);
		if (tmp < 0) {
			e = errno;
			goto fail;
		}
#ifdef __wasilibc_unmodified_upstream
		__syscall(SYS_close, p[1-op]);
#else
		close(p[1-op]);
#endif
		p[1-op] = tmp;
	}

	e = ENOMEM;
	if (!posix_spawn_file_actions_init(&fa)) {
#ifdef __linux__
		/* firebox#2XE: POSIX popen() "shall ensure that any streams from
		 * previous popen() calls that remain open in the parent process are
		 * closed in the new child process". musl does it with this loop
		 * (upstream 1.2.6 popen.c); this copy predates it, so a second
		 * popen's sh inherited the first stream's fd, which popen leaves
		 * without FD_CLOEXEC (mode "r"/"w"). Alpine closes it (MEASURED).
		 * The open-file list lock is held until the new stream's pipe_pid
		 * is set, so a concurrent popen sees it, and it replaces FLOCK(f)
		 * as upstream does: fflush(NULL) takes the list lock, then each
		 * stream's, so holding FLOCK(f) while waiting on the list lock
		 * would invert that order. Linux family only: the legacy objects
		 * stay byte-identical.
		 *
		 * A stream whose fd the program closed itself (close(fileno(fp)))
		 * stays listed with a stale number, which this pipe may now hold.
		 * The new child's own end is skipped, as glibc's popen skips it;
		 * closing it before the dup2 failed the spawn with EBADF. */
		for (FILE *l = *__ofl_lock(); l; l=l->next)
			if (l->pipe_pid && l->fd != p[1-op]
			    && posix_spawn_file_actions_addclose(&fa, l->fd))
				goto fail_ofl;
#endif
		if (!posix_spawn_file_actions_adddup2(&fa, p[1-op], 1-op)) {
			if (!(e = posix_spawn(&pid, "/bin/sh", &fa, 0,
			    (char *[]){ "sh", "-c", (char *)cmd, 0 }, __environ))) {
				posix_spawn_file_actions_destroy(&fa);
				f->pipe_pid = pid;
				if (!strchr(mode, 'e'))
					fcntl(p[op], F_SETFD, 0);
#ifdef __wasilibc_unmodified_upstream
				__syscall(SYS_close, p[1-op]);
#else
				close(p[1-op]);
#endif
#ifdef __linux__
				__ofl_unlock();
#else
				FUNLOCK(f);
#endif
				return f;
			}
		}
#ifdef __linux__
fail_ofl:
		__ofl_unlock();
#endif
		posix_spawn_file_actions_destroy(&fa);
	}
fail:
	fclose(f);
#ifdef __wasilibc_unmodified_upstream
	__syscall(SYS_close, p[1-op]);
#else
	close(p[1-op]);
#endif

	errno = e;
	return 0;
}
