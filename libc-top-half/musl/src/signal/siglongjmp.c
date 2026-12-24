#include <setjmp.h>
#include <signal.h>
#include <setjmp.h>
#ifdef __wasilibc_unmodified_upstream
#include "syscall.h"
#endif
#include "pthread_impl.h"

#ifdef __wasilibc_unmodified_upstream
_Noreturn void siglongjmp(sigjmp_buf buf, int ret)
{
	/* If sigsetjmp was called with nonzero savemask flag, the address
	 * longjmp will return to is inside of sigsetjmp. The signal mask
	 * will then be restored in the returned-to context instead of here,
	 * which matters if the context we are returning from may not have
	 * sufficient stack space for signal delivery. */
	longjmp(buf, ret);
}
#else
/* WASIX siglongjmp is defined in src/signal/sigsetjmp_wasix.c alongside
 * the sigsetjmp counterpart, so both can share the TLS saved-mask slot.
 * See issue #24 patch E and issue #37. */
#endif