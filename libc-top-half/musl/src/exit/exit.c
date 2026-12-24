#include <stdlib.h>
#include <stdint.h>
#include "libc.h"
#include "pthread_impl.h"
#include "atomic.h"
#include "syscall.h"

static void dummy()
{
}

/* atexit.c and __stdio_exit.c override these. the latter is linked
 * as a consequence of linking either __toread.c or __towrite.c. */
weak_alias(dummy, __funcs_on_exit);
weak_alias(dummy, __stdio_exit);
#ifdef __wasilibc_unmodified_upstream // fini
weak_alias(dummy, _fini);

extern weak hidden void (*const __fini_array_start)(void), (*const __fini_array_end)(void);

static void libc_exit_fini(void)
{
	uintptr_t a = (uintptr_t)&__fini_array_end;
	for (; a>(uintptr_t)&__fini_array_start; a-=sizeof(void(*)()))
		(*(void (**)())(a-sizeof(void(*)())))();
	_fini();
}

weak_alias(libc_exit_fini, __libc_exit_fini);
#endif

#ifdef __linux__
hidden volatile int __exit_lock[1];
#define exit_lock __exit_lock
#endif

#ifdef __wasilibc_unmodified_upstream // WASI libc uses a custom exit
_Noreturn void exit(int code)
{
	/* Handle potentially concurrent or recursive calls to exit,
	 * whose behaviors have traditionally been undefined by the
	 * standards. Using a custom lock here avoids pulling in lock
	 * machinery and lets us trap recursive calls while supporting
	 * multiple threads contending to be the one to exit(). */
	static volatile int exit_lock[1];
	int tid =  __pthread_self()->tid;
	int prev = a_cas(exit_lock, 0, tid);
	if (prev == tid) a_crash();
	else if (prev) for (;;) __sys_pause();

	__funcs_on_exit();
	__libc_exit_fini();
	__stdio_exit();
	_Exit(code);
}
#else
// Split out the cleanup functions so that we can call them without calling
// _Exit if we don't need to. This allows _start to just return if main
// returns 0.
void __wasm_call_dtors(void)
{
#ifdef __linux__
	/* Upstream's exit() takes this lock. Here it sits where exit() and a
	 * return from main meet, since main's return doesn't go through exit().
	 * A second thread waits until the process is gone; before, both ran the
	 * handlers and closed the streams at once.
	 * Not as upstream: the thread that holds it may come back. exit() in an
	 * atexit handler then runs the handlers that are left, as on glibc and
	 * as here so far, where upstream crashes. A fork child starts with it
	 * free (_Fork.c): in its copy the holder is gone. A vfork child shares
	 * the parent's, so whoever is alone takes it over. */
	int tid = __pthread_self()->tid;
	int prev = a_cas(exit_lock, 0, tid);
	if (prev && prev != tid) {
		if (libc.threads_minus_1)
			for (;;) __wait(exit_lock, 0, prev, 1);
		a_store(exit_lock, tid);
	}
#endif
	__funcs_on_exit();
	__stdio_exit();
}

_Noreturn void exit(int code)
{
	__wasm_call_dtors();
	_Exit(code);
}
#endif
