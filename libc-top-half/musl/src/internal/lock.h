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
/* firebox#H38 — for a lock whose memory goes away while it is held: the block
 * is about to be freed, or the frame it is in to return. musl may simply drop
 * such a lock. Here __lock also put its address on the thread's held-lock
 * list, and the thread's exit stores 0 at every address still there, by then
 * someone else's memory. This takes it off the list; it does not touch the
 * lock and wakes nobody. */
hidden void __firebox_deregister_held_lock(volatile int *);
#define LOCK_DIES(x) __firebox_deregister_held_lock(x)
#else
// No locking needed.
#define LOCK(x) ((void)0)
#define UNLOCK(x) ((void)0)
#define LOCK_FORK_CHILD(x) ((void)0)
#define LOCK_DIES(x) ((void)0)
#endif

#endif
