/*
 * firebox#S7K: process_vm_readv(2) and process_vm_writev(2). Every process
 * is its own wasm instance, and no instance can reach another's memory, so
 * another live process is EPERM, "the caller does not have permission to
 * access the address space of the process" (Linux's answer without ptrace
 * access), and one that does not exist is ESRCH. A process naming itself is
 * served: the iovecs are copied in order within its own memory, and a range
 * outside the memory is EFAULT, with the partial count if bytes were copied
 * before it, as Linux reports a partial transfer.
 */
#define _GNU_SOURCE
#include <sys/uio.h>
#include <signal.h>
#include <unistd.h>
#include <limits.h>
#include <stdint.h>
#include <string.h>
#include <errno.h>

static int in_memory(const void *p, size_t len)
{
	uintptr_t top = (uintptr_t)__builtin_wasm_memory_size(0) * 65536;
	uintptr_t a = (uintptr_t)p;
	return a <= top && len <= top - a;
}

static ssize_t vm_copy(pid_t pid, const struct iovec *lvec, unsigned long ln,
                       const struct iovec *rvec, unsigned long rn, unsigned long flags, int write)
{
	if (flags || ln > IOV_MAX || rn > IOV_MAX) {
		errno = EINVAL;
		return -1;
	}
	if (pid != getpid()) {
		if (kill(pid, 0) < 0 && errno == ESRCH) return -1;
		errno = EPERM;
		return -1;
	}
	size_t done = 0, lo = 0, ro = 0;
	unsigned long li = 0, ri = 0;
	while (li < ln && ri < rn) {
		size_t lleft = lvec[li].iov_len - lo, rleft = rvec[ri].iov_len - ro;
		if (!lleft) { li++; lo = 0; continue; }
		if (!rleft) { ri++; ro = 0; continue; }
		size_t k = lleft < rleft ? lleft : rleft;
		char *l = (char *)lvec[li].iov_base + lo, *r = (char *)rvec[ri].iov_base + ro;
		if (!in_memory(l, k) || !in_memory(r, k)) {
			if (done) return (ssize_t)done;
			errno = EFAULT;
			return -1;
		}
		if (write) memmove(r, l, k);
		else memmove(l, r, k);
		done += k;
		lo += k;
		ro += k;
	}
	return (ssize_t)done;
}

ssize_t process_vm_writev(pid_t pid, const struct iovec *lvec, unsigned long liovcnt,
                          const struct iovec *rvec, unsigned long riovcnt, unsigned long flags)
{
	return vm_copy(pid, lvec, liovcnt, rvec, riovcnt, flags, 1);
}

ssize_t process_vm_readv(pid_t pid, const struct iovec *lvec, unsigned long liovcnt,
                         const struct iovec *rvec, unsigned long riovcnt, unsigned long flags)
{
	return vm_copy(pid, lvec, liovcnt, rvec, riovcnt, flags, 0);
}
