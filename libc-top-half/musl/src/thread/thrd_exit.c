#include <threads.h>
#include <pthread.h>
#include <stdint.h>

_Noreturn void thrd_exit(int result)
{
	/* The older family's header doesn't say that this never returns. */
	for (;;) __pthread_exit((void*)(intptr_t)result);
}
