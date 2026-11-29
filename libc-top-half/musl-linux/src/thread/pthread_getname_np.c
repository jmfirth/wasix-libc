/*
 * firebox#B16 L5 (#R5H): thread names, over prctl's PR_GET_NAME/PR_SET_NAME
 * (see linux/prctl.c). No thread can be renamed, so every thread's name is
 * the process's, the host's /proc/self/comm, for whichever thread is asked
 * about; musl reads another thread's from /proc/self/task/<tid>/comm, which
 * this procfs does not have, and the answer would be the same.
 *
 * pthread_setname_np replaces the legacy tree's, which returned 0 and kept
 * nothing: a false success (a name set and read back came back unchanged).
 * Here it succeeds only for the name the thread already has; otherwise it
 * returns prctl's EINVAL. ERANGE for a name over 15 bytes, as Linux.
 */
#define _GNU_SOURCE
#include <pthread.h>
#include <string.h>
#include <errno.h>

int __fbx_task_name(char name[16]);

int pthread_getname_np(pthread_t thread, char *name, size_t len)
{
	char cur[16];
	if (len < 16) return ERANGE;
	if (__fbx_task_name(cur)) return errno;
	memcpy(name, cur, 16);
	return 0;
}

int pthread_setname_np(pthread_t thread, const char *name)
{
	char cur[16];
	if (strnlen(name, 16) > 15) return ERANGE;
	if (__fbx_task_name(cur)) return errno;
	return strcmp(name, cur) ? EINVAL : 0;
}
