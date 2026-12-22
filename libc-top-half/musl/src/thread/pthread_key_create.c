#include "pthread_impl.h"
#ifndef __wasilibc_unmodified_upstream
#include "fbx_fncall.h"  /* firebox#DFZ */
#endif

volatile size_t __pthread_tsd_size = sizeof(void *) * PTHREAD_KEYS_MAX;
void *__pthread_tsd_main[PTHREAD_KEYS_MAX] = { 0 };

static void (*keys[PTHREAD_KEYS_MAX])(void *);

static pthread_rwlock_t key_lock = PTHREAD_RWLOCK_INITIALIZER;

static pthread_key_t next_key;

#ifndef __wasilibc_unmodified_upstream
/* fork() holds the key lock across the copy (as upstream musl since 1.2.3), so a
 * child does not inherit it held by a thread it lacks: every exiting thread
 * scans the keys under it. Every holder blocks application signals: a handler
 * that forked would wait for the writer it interrupted, and in the child it
 * would reset the lock under a reader, whose unlock then left it held for
 * ever. */
hidden void __pthread_key_atfork(int who)
{
	if (who<0) __pthread_rwlock_rdlock(&key_lock);
	else if (!who) __pthread_rwlock_unlock(&key_lock);
	else key_lock = (pthread_rwlock_t)PTHREAD_RWLOCK_INITIALIZER;
}

static void key_wrlock(sigset_t *old, int *saved)
{
	sigset_t app;
	sigfillset(&app);
	*saved = pthread_sigmask(SIG_BLOCK, &app, old) == 0;
	__pthread_rwlock_wrlock(&key_lock);
}

static void key_unlock(const sigset_t *old, int saved)
{
	__pthread_rwlock_unlock(&key_lock);
	if (saved) pthread_sigmask(SIG_SETMASK, old, 0);
}

static void key_rdlock(sigset_t *old, int *saved)
{
	sigset_t app;
	sigfillset(&app);
	*saved = pthread_sigmask(SIG_BLOCK, &app, old) == 0;
	__pthread_rwlock_rdlock(&key_lock);
}
#else
#define key_rdlock(old, saved) __pthread_rwlock_rdlock(&key_lock)
#define key_wrlock(old, saved) __pthread_rwlock_wrlock(&key_lock)
#define key_unlock(old, saved) __pthread_rwlock_unlock(&key_lock)
#endif

static void nodtor(void *dummy)
{
}

static void dummy_0(void)
{
}

#ifdef __wasilibc_unmodified_upstream
weak_alias(dummy_0, __tl_lock);
weak_alias(dummy_0, __tl_unlock);
#endif

int __pthread_key_create(pthread_key_t *k, void (*dtor)(void *))
{
	pthread_t self = __pthread_self();

	/* This can only happen in the main thread before
	 * pthread_create has been called. */
	if (!self->tsd) self->tsd = __pthread_tsd_main;

	/* Purely a sentinel value since null means slot is free. */
	if (!dtor) dtor = nodtor;

	sigset_t old;
	int saved;
	key_wrlock(&old, &saved);
	pthread_key_t j = next_key;
	do {
		if (!keys[j]) {
			keys[next_key = *k = j] = dtor;
			key_unlock(&old, saved);
			return 0;
		}
	} while ((j=(j+1)%PTHREAD_KEYS_MAX) != next_key);

	key_unlock(&old, saved);
	return EAGAIN;
}

int __pthread_key_delete(pthread_key_t k)
{
	sigset_t set;
	int saved;
	pthread_t self = __pthread_self(), td=self;

#ifdef __wasilibc_unmodified_upstream
	__block_app_sigs(&set);
#endif
	key_wrlock(&set, &saved);

	__tl_lock();
	do td->tsd[k] = 0;
	while ((td=td->next)!=self);
	__tl_unlock();

	keys[k] = 0;

	key_unlock(&set, saved);
#ifdef __wasilibc_unmodified_upstream
	__restore_sigs(&set);
#endif

	return 0;
}

void __pthread_tsd_run_dtors()
{
	pthread_t self = __pthread_self();
	int i, j, saved;
	sigset_t old;
	for (j=0; self->tsd_used && j<PTHREAD_DESTRUCTOR_ITERATIONS; j++) {
		key_rdlock(&old, &saved);
		self->tsd_used = 0;
		for (i=0; i<PTHREAD_KEYS_MAX; i++) {
			void *val = self->tsd[i];
			void (*dtor)(void *) = keys[i];
			self->tsd[i] = 0;
			if (val && dtor && dtor != nodtor) {
				key_unlock(&old, saved);
#ifdef __wasilibc_unmodified_upstream
				dtor(val);
#else
				__FBX_CALL_V1(dtor, val);  /* firebox#DFZ: see fbx_fncall.h */
#endif
				key_rdlock(&old, &saved);
			}
		}
		key_unlock(&old, saved);
	}
}

weak_alias(__pthread_key_create, pthread_key_create);
weak_alias(__pthread_key_delete, pthread_key_delete);
