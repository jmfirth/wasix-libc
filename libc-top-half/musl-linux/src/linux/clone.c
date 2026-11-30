/*
 * firebox#S7K: clone(2), the glibc/musl wrapper clone(fn, stack, flags, arg,
 * ptid, tls, ctid). Every process is its own wasm instance (invariant 12),
 * so the clones this substrate can make are the ones that make a process
 * with a copy of this one: fork, with fn(arg) run in the child and its
 * return the child's exit status. The child runs fn on its copy of the
 * caller's stack rather than on `stack`, which differs from Linux only in
 * the addresses fn's locals have. CLONE_PARENT_SETTID and CLONE_CHILD_SETTID
 * are honoured; SIGCHLD is the only exit signal the host reports.
 *
 * Refused:
 *  - a new namespace: EPERM, as for unshare() (no Firebox process holds
 *    CAP_SYS_ADMIN; a default container answers the same).
 *  - CLONE_VM, CLONE_THREAD, CLONE_SIGHAND, CLONE_FILES, CLONE_FS,
 *    CLONE_VFORK, CLONE_SETTLS, CLONE_PARENT and the rest: a child sharing
 *    the caller's memory, descriptor table or fs state, or a thread, is not
 *    something fork makes, and making one silently by fork would lose the
 *    child's writes the caller is waiting to read (a CLONE_VM|CLONE_VFORK
 *    spawn helper reports exec failure that way). ENOSYS, as musl's own
 *    clone() answers on an arch with no __clone; threads are pthread_create.
 *  - no fn or no stack: EINVAL, as glibc and the kernel decide it.
 */
#define _GNU_SOURCE
#include <sched.h>
#include <signal.h>
#include <stdarg.h>
#include <unistd.h>
#include <errno.h>

#define FBX_CLONE_NS (CLONE_NEWNS | CLONE_NEWCGROUP | CLONE_NEWUTS | CLONE_NEWIPC | \
	CLONE_NEWUSER | CLONE_NEWPID | CLONE_NEWNET)

int clone(int (*func)(void *), void *stack, int flags, void *arg, ...)
{
	va_list ap;
	pid_t *ptid = 0, *ctid = 0;
	va_start(ap, arg);
	if (flags & (CLONE_PARENT_SETTID | CLONE_SETTLS | CLONE_CHILD_SETTID | CLONE_CHILD_CLEARTID))
		ptid = va_arg(ap, pid_t *);
	if (flags & (CLONE_SETTLS | CLONE_CHILD_SETTID | CLONE_CHILD_CLEARTID)) {
		(void)va_arg(ap, void *);
		ctid = va_arg(ap, pid_t *);
	}
	va_end(ap);

	if (!func || !stack) {
		errno = EINVAL;
		return -1;
	}
	if ((unsigned)flags & FBX_CLONE_NS) {
		errno = EPERM;
		return -1;
	}
	unsigned rest = (unsigned)flags & ~0xffu & ~(unsigned)(CLONE_PARENT_SETTID | CLONE_CHILD_SETTID);
	if (rest || (flags & 0xff) != SIGCHLD) {
		errno = ENOSYS;
		return -1;
	}
	pid_t p = fork();
	if (p > 0 && (flags & CLONE_PARENT_SETTID) && ptid) *ptid = p;
	if (p == 0) {
		if ((flags & CLONE_CHILD_SETTID) && ctid) *ctid = gettid();
		_exit(func(arg));
	}
	return p;
}
