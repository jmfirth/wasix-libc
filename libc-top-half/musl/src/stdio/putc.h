#include "stdio_impl.h"
#if defined(__wasilibc_unmodified_upstream) || defined(_REENTRANT)
#include "pthread_impl.h"

#ifdef __GNUC__
__attribute__((__noinline__))
#endif
static int locking_putc(int c, FILE *f)
{
	if (a_cas(&f->lock, 0, WASIX_NO_LOCK_TID)) {
		/* firebox#H38 — __lockfile puts the lock on the thread's held-lock
		 * list, so __unlockfile must take it off: the bare a_swap below
		 * would leave it there for the thread's exit to write to. */
		__lockfile(f);
		c = putc_unlocked(c, f);
		__unlockfile(f);
		return c;
	}
	c = putc_unlocked(c, f);
	if (a_swap(&f->lock, 0) & MAYBE_WAITERS)
		__wake(&f->lock, 1, 1);
	return c;
}
#endif

static inline int do_putc(int c, FILE *f)
{
#if defined(__wasilibc_unmodified_upstream) || defined(_REENTRANT)
	int l = f->lock;
	if (l < 0 || l && (l & ~MAYBE_WAITERS) == __pthread_self()->tid)
		return putc_unlocked(c, f);
	return locking_putc(c, f);
#else
	// With no threads, locking is unnecessary.
	return putc_unlocked(c, f);
#endif
}
