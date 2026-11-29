/*
 * firebox#B16 L5 (#R5H): System V shared memory needs a host-wide key
 * namespace and segments that map into several processes' memories (the
 * host's shm_* imports serve POSIX shm_open, not shmget's id/attach-count
 * lifecycle): class 4. Until then ENOSYS, as on a kernel without the
 * facility; shmat answers (void *)-1 as shmat(2) does on failure.
 */
#include <sys/shm.h>
#include <errno.h>

int shmget(key_t key, size_t size, int flag)
{
	errno = ENOSYS;
	return -1;
}

int shmctl(int id, int cmd, struct shmid_ds *buf)
{
	errno = ENOSYS;
	return -1;
}

void *shmat(int id, const void *addr, int flag)
{
	errno = ENOSYS;
	return (void *)-1;
}

int shmdt(const void *addr)
{
	errno = ENOSYS;
	return -1;
}
