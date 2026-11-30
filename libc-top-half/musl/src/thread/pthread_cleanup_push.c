#include "pthread_impl.h"
#ifndef __wasilibc_unmodified_upstream
#include "fbx_fncall.h"  /* firebox#DFZ */
#endif

#ifdef __wasilibc_unmodified_upstream
static void dummy(struct __ptcb *cb)
{
}
weak_alias(dummy, __do_cleanup_push);
weak_alias(dummy, __do_cleanup_pop);
#endif

void _pthread_cleanup_push(struct __ptcb *cb, void (*f)(void *), void *x)
{
	cb->__f = f;
	cb->__x = x;
	__do_cleanup_push(cb);
}

void _pthread_cleanup_pop(struct __ptcb *cb, int run)
{
	__do_cleanup_pop(cb);
#ifdef __wasilibc_unmodified_upstream
	if (run) cb->__f(cb->__x);
#else
	if (run) __FBX_CALL_V1(cb->__f, cb->__x);  /* firebox#DFZ: see fbx_fncall.h */
#endif
}
