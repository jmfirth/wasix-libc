#ifndef LOCK_H
#define LOCK_H

#if defined(__wasilibc_unmodified_upstream) || defined(_REENTRANT)
hidden void __lock(volatile int *);
hidden void __unlock(volatile int *);
#define LOCK(x) __lock(x)
#define UNLOCK(x) __unlock(x)
/* In a fork child: free a lock the forking thread took before the copy. The
 * word it copied can also count threads that were waiting for it, which the
 * child does not have, so it is cleared rather than unlocked. */
hidden void __lock_fork_child(volatile int *);
#define LOCK_FORK_CHILD(x) __lock_fork_child(x)
#else
// No locking needed.
#define LOCK(x) ((void)0)
#define UNLOCK(x) ((void)0)
#define LOCK_FORK_CHILD(x) ((void)0)
#endif

#endif
