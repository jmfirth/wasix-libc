#include <stdlib.h>
#include "libc.h"
#include "lock.h"
#include "fork_impl.h"
#ifndef __wasilibc_unmodified_upstream
#include "fbx_fncall.h"  /* firebox#DFZ */
#endif

#define COUNT 32

static void (*funcs[COUNT])(void);
static int count;
#if defined(__wasilibc_unmodified_upstream) || defined(_REENTRANT)
static volatile int lock[1];
volatile int *const __at_quick_exit_lockptr = lock;
#endif

void __funcs_on_quick_exit()
{
	void (*func)(void);
	LOCK(lock);
	while (count > 0) {
		func = funcs[--count];
		UNLOCK(lock);
#ifdef __wasilibc_unmodified_upstream
		func();
#else
		__FBX_CALL_V0(func);  /* firebox#DFZ: see fbx_fncall.h */
#endif
		LOCK(lock);
	}
}

int at_quick_exit(void (*func)(void))
{
	int r = 0;
	LOCK(lock);
	if (count == 32) r = -1;
	else funcs[count++] = func;
	UNLOCK(lock);
	return r;
}
