/*
 * firebox#B16 L5 (#R5H): System V message queues need a host-wide key
 * namespace and queue store (the host has one for semaphores, sysv_sem_*,
 * and none for messages): class 4. Until then they fail as on a kernel built
 * without the facility: ENOSYS.
 */
#include <sys/msg.h>
#include <errno.h>

int msgget(key_t key, int flag)
{
	errno = ENOSYS;
	return -1;
}

int msgctl(int q, int cmd, struct msqid_ds *buf)
{
	errno = ENOSYS;
	return -1;
}

ssize_t msgrcv(int q, void *m, size_t len, long type, int flag)
{
	errno = ENOSYS;
	return -1;
}

int msgsnd(int q, const void *m, size_t len, int flag)
{
	errno = ENOSYS;
	return -1;
}
