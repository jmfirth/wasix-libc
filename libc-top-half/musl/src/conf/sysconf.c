#include <unistd.h>
#include <limits.h>
#include <errno.h>
#include <stdint.h>
// firebox#48H: <sys/resource.h> for _SC_OPEN_MAX's getrlimit(RLIMIT_NOFILE).
#include <sys/resource.h>
#if defined(__wasilibc_unmodified_upstream) || defined(__linux__) // the older family has none
#include <signal.h>
#endif
#include <sys/sysinfo.h>
#ifdef __wasilibc_unmodified_upstream
#include "syscall.h"
#else
#include <wasi/api.h>
#endif
#include "libc.h"

#ifndef __wasilibc_unmodified_upstream
#include <__wasilibc_mq.h>
#endif

#define JT(x) (-256|(x))
#define VER JT(1)
#define JT_ARG_MAX JT(2)
#ifdef __wasilibc_unmodified_upstream // WASI has no mq
#define JT_MQ_PRIO_MAX JT(3)
#endif
#define JT_PAGE_SIZE JT(4)
#if defined(__wasilibc_unmodified_upstream) || defined(__linux__) // the older family has none
#define JT_SEM_VALUE_MAX JT(5)
#endif
#define JT_NPROCESSORS_CONF JT(6)
#define JT_NPROCESSORS_ONLN JT(7)
#define JT_PHYS_PAGES JT(8)
#define JT_AVPHYS_PAGES JT(9)
#define JT_ZERO JT(10)
#define JT_DELAYTIMER_MAX JT(11)
/* firebox#R94: sysconf(_SC_THREAD_STACK_MIN) must be a multiple of the page
 * size for Open-POSIX threads_scenarii.c to run its 16 pthread create/exit/
 * join/detach scenarios (it does `if (minstacksize % pagesize) UNTESTED`).
 * wasm has no sub-page stacks, so the arch-correct reported minimum is
 * PTHREAD_STACK_MIN rounded up to a whole page. This is a REPORTED-value
 * change ONLY: the PTHREAD_STACK_MIN macro (limits.h) stays 2048, so the
 * pthread_attr_setstacksize/setstack EINVAL floor and the real thread-stack
 * allocation minimum are unchanged (no 32x floor raise, no wasted memory). */
#define JT_MINSIGSTKSZ JT(12)
#define JT_SIGSTKSZ JT(13)
#define JT_THREAD_STACK_MIN JT(14)

#define RLIM(x) (-32768|(RLIMIT_ ## x))

long sysconf(int name)
{
	static const short values[] = {
		[_SC_ARG_MAX] = JT_ARG_MAX,
#if defined(__wasilibc_unmodified_upstream) || defined(__linux__) // the older family has none
		[_SC_CHILD_MAX] = RLIM(NPROC),
#else
		// Not supported on wasi.
		[_SC_CHILD_MAX] = -1,
#endif
		[_SC_CLK_TCK] = 100,
		[_SC_NGROUPS_MAX] = 32,
		// firebox#48H: the host fd table enforces RLIMIT_NOFILE and getrlimit
		// reports it, so _SC_OPEN_MAX is its soft limit exactly as on Linux
		// (it was -1, "no limit", while EMFILE was already enforced at 1024).
		[_SC_OPEN_MAX] = RLIM(NOFILE),

		[_SC_STREAM_MAX] = -1,
		[_SC_TZNAME_MAX] = TZNAME_MAX,
		[_SC_JOB_CONTROL] = 1,
		[_SC_SAVED_IDS] = 1,
		[_SC_REALTIME_SIGNALS] = VER,
		[_SC_PRIORITY_SCHEDULING] = -1,
		[_SC_TIMERS] = VER,
		[_SC_ASYNCHRONOUS_IO] = VER,
		[_SC_PRIORITIZED_IO] = -1,
		[_SC_SYNCHRONIZED_IO] = -1,
		[_SC_FSYNC] = VER,
		[_SC_MAPPED_FILES] = VER,
		[_SC_MEMLOCK] = VER,
		[_SC_MEMLOCK_RANGE] = VER,
		[_SC_MEMORY_PROTECTION] = VER,
		[_SC_MESSAGE_PASSING] = VER,
		[_SC_SEMAPHORES] = VER,
		[_SC_SHARED_MEMORY_OBJECTS] = VER,
		[_SC_AIO_LISTIO_MAX] = -1,
		[_SC_AIO_MAX] = -1,
		[_SC_AIO_PRIO_DELTA_MAX] = JT_ZERO, /* ?? */
		[_SC_DELAYTIMER_MAX] = JT_DELAYTIMER_MAX,
#ifdef __wasilibc_unmodified_upstream // WASI has no mq
		[_SC_MQ_OPEN_MAX] = -1,
		[_SC_MQ_PRIO_MAX] = JT_MQ_PRIO_MAX,
#endif
		[_SC_VERSION] = VER,
		[_SC_PAGE_SIZE] = JT_PAGE_SIZE,
#if defined(__wasilibc_unmodified_upstream) || defined(__linux__) // the older family has none
		[_SC_RTSIG_MAX] = _NSIG - 1 - 31 - 3,
#else
		// Not supported on wasi.
		[_SC_RTSIG_MAX] = -1,
#endif
#if defined(__wasilibc_unmodified_upstream) || defined(__linux__) // the older family has none
		[_SC_SEM_NSEMS_MAX] = SEM_NSEMS_MAX,
		[_SC_SEM_VALUE_MAX] = JT_SEM_VALUE_MAX,
#else
		[_SC_SEM_NSEMS_MAX] = -1,
		[_SC_SEM_VALUE_MAX] = -1,
#endif
		[_SC_SIGQUEUE_MAX] = -1,
		[_SC_TIMER_MAX] = -1,
#if defined(__wasilibc_unmodified_upstream) || defined(__linux__) // the older family has none
		[_SC_BC_BASE_MAX] = _POSIX2_BC_BASE_MAX,
		[_SC_BC_DIM_MAX] = _POSIX2_BC_DIM_MAX,
		[_SC_BC_SCALE_MAX] = _POSIX2_BC_SCALE_MAX,
		[_SC_BC_STRING_MAX] = _POSIX2_BC_STRING_MAX,
#else
		[_SC_BC_BASE_MAX] = -1,
		[_SC_BC_DIM_MAX] = -1,
		[_SC_BC_SCALE_MAX] = -1,
		[_SC_BC_STRING_MAX] = -1,
#endif
		[_SC_COLL_WEIGHTS_MAX] = COLL_WEIGHTS_MAX,
		[_SC_EXPR_NEST_MAX] = -1,
		[_SC_LINE_MAX] = -1,
		[_SC_RE_DUP_MAX] = RE_DUP_MAX,
		[_SC_2_VERSION] = VER,
		[_SC_2_C_BIND] = VER,
		[_SC_2_C_DEV] = -1,
		[_SC_2_FORT_DEV] = -1,
		[_SC_2_FORT_RUN] = -1,
		[_SC_2_SW_DEV] = -1,
		[_SC_2_LOCALEDEF] = -1,
		[_SC_IOV_MAX] = IOV_MAX,
		/* firebox#S7V: the nothreads profile has no thread creation, so
		 * sysconf(_SC_THREADS) must return -1 — the POSIX answer for an
		 * unsupported optional feature. Kept in lockstep with unistd.h's
		 * _POSIX_THREADS gate; a sysconf that disagreed with its own
		 * feature-test macro is the #XE4/#M31 incoherence class. */
#ifdef __FIREBOX_NO_THREADS__
		[_SC_THREADS] = -1,
#else
		[_SC_THREADS] = VER,
#endif
		[_SC_THREAD_SAFE_FUNCTIONS] = VER,
		[_SC_GETGR_R_SIZE_MAX] = -1,
		[_SC_GETPW_R_SIZE_MAX] = -1,
		[_SC_LOGIN_NAME_MAX] = 256,
		[_SC_TTY_NAME_MAX] = TTY_NAME_MAX,
#if defined(__wasilibc_unmodified_upstream) || defined(_REENTRANT)
		[_SC_THREAD_DESTRUCTOR_ITERATIONS] = PTHREAD_DESTRUCTOR_ITERATIONS,
		[_SC_THREAD_KEYS_MAX] = PTHREAD_KEYS_MAX,
		[_SC_THREAD_STACK_MIN] = JT_THREAD_STACK_MIN,
#else
		[_SC_THREAD_DESTRUCTOR_ITERATIONS] = -1,
		[_SC_THREAD_KEYS_MAX] = -1,
		[_SC_THREAD_STACK_MIN] = -1,
#endif
		[_SC_THREAD_THREADS_MAX] = -1,
		[_SC_THREAD_ATTR_STACKADDR] = VER,
		[_SC_THREAD_ATTR_STACKSIZE] = VER,
		[_SC_THREAD_PRIORITY_SCHEDULING] = VER,
		[_SC_THREAD_PRIO_INHERIT] = -1,
		[_SC_THREAD_PRIO_PROTECT] = -1,
		[_SC_THREAD_PROCESS_SHARED] = VER,
		[_SC_NPROCESSORS_CONF] = JT_NPROCESSORS_CONF,
		[_SC_NPROCESSORS_ONLN] = JT_NPROCESSORS_ONLN,
		[_SC_PHYS_PAGES] = JT_PHYS_PAGES,
		[_SC_AVPHYS_PAGES] = JT_AVPHYS_PAGES,
		[_SC_ATEXIT_MAX] = -1,
		[_SC_PASS_MAX] = -1,
		[_SC_XOPEN_VERSION] = _XOPEN_VERSION,
		[_SC_XOPEN_XCU_VERSION] = _XOPEN_VERSION,
		[_SC_XOPEN_UNIX] = 1,
		[_SC_XOPEN_CRYPT] = -1,
		[_SC_XOPEN_ENH_I18N] = 1,
		[_SC_XOPEN_SHM] = 1,
		[_SC_2_CHAR_TERM] = -1,
		[_SC_2_UPE] = -1,
		[_SC_XOPEN_XPG2] = -1,
		[_SC_XOPEN_XPG3] = -1,
		[_SC_XOPEN_XPG4] = -1,
		[_SC_NZERO] = NZERO,
		[_SC_XBS5_ILP32_OFF32] = -1,
		[_SC_XBS5_ILP32_OFFBIG] = sizeof(long)==4 ? 1 : -1,
		[_SC_XBS5_LP64_OFF64] = sizeof(long)==8 ? 1 : -1,
		[_SC_XBS5_LPBIG_OFFBIG] = -1,
		[_SC_XOPEN_LEGACY] = -1,
		[_SC_XOPEN_REALTIME] = -1,
		[_SC_XOPEN_REALTIME_THREADS] = -1,
		[_SC_ADVISORY_INFO] = VER,
		[_SC_BARRIERS] = VER,
		[_SC_CLOCK_SELECTION] = VER,
		[_SC_CPUTIME] = VER,
		[_SC_THREAD_CPUTIME] = VER,
		[_SC_MONOTONIC_CLOCK] = VER,
		[_SC_READER_WRITER_LOCKS] = VER,
		[_SC_SPIN_LOCKS] = VER,
		[_SC_REGEXP] = 1,
		[_SC_SHELL] = 1,
		[_SC_SPAWN] = VER,
		[_SC_SPORADIC_SERVER] = -1,
		[_SC_THREAD_SPORADIC_SERVER] = -1,
		[_SC_TIMEOUTS] = VER,
		[_SC_TYPED_MEMORY_OBJECTS] = -1,
		[_SC_2_PBS] = -1,
		[_SC_2_PBS_ACCOUNTING] = -1,
		[_SC_2_PBS_LOCATE] = -1,
		[_SC_2_PBS_MESSAGE] = -1,
		[_SC_2_PBS_TRACK] = -1,
		[_SC_SYMLOOP_MAX] = SYMLOOP_MAX,
		[_SC_STREAMS] = JT_ZERO,
		[_SC_2_PBS_CHECKPOINT] = -1,
		[_SC_V6_ILP32_OFF32] = -1,
		[_SC_V6_ILP32_OFFBIG] = sizeof(long)==4 ? 1 : -1,
		[_SC_V6_LP64_OFF64] = sizeof(long)==8 ? 1 : -1,
		[_SC_V6_LPBIG_OFFBIG] = -1,
		[_SC_HOST_NAME_MAX] = HOST_NAME_MAX,
		[_SC_TRACE] = -1,
		[_SC_TRACE_EVENT_FILTER] = -1,
		[_SC_TRACE_INHERIT] = -1,
		[_SC_TRACE_LOG] = -1,

		[_SC_IPV6] = VER,
		[_SC_RAW_SOCKETS] = VER,
		[_SC_V7_ILP32_OFF32] = -1,
		[_SC_V7_ILP32_OFFBIG] = sizeof(long)==4 ? 1 : -1,
		[_SC_V7_LP64_OFF64] = sizeof(long)==8 ? 1 : -1,
		[_SC_V7_LPBIG_OFFBIG] = -1,
		[_SC_SS_REPL_MAX] = -1,
		[_SC_TRACE_EVENT_NAME_MAX] = -1,
		[_SC_TRACE_NAME_MAX] = -1,
		[_SC_TRACE_SYS_MAX] = -1,
		[_SC_TRACE_USER_EVENT_MAX] = -1,
		[_SC_XOPEN_STREAMS] = JT_ZERO,
		[_SC_THREAD_ROBUST_PRIO_INHERIT] = -1,
		[_SC_THREAD_ROBUST_PRIO_PROTECT] = -1,

#ifdef _SC_MINSIGSTKSZ // not in the older family's headers
		[_SC_MINSIGSTKSZ] = JT_MINSIGSTKSZ,
		[_SC_SIGSTKSZ] = JT_SIGSTKSZ,
#endif
	};

	// firebox#SAH: _SC_MEMORY_PROTECTION is a NATIVE-only capability (host
	// mprotect + trap→guest-SIGSEGV translation; capability-profiles tier-3,
	// #5WQ/#1BK). The SAME shared libc build must answer honestly on BOTH
	// profiles, so we advertise it via a runtime substrate probe rather than the
	// static `values[_SC_MEMORY_PROTECTION] = VER` (which cannot distinguish
	// native from browser): the mprotect_host libcall enforces on native (a
	// len==0 no-op probe returns 0) and is absent on the browser js/v8 backends
	// (returns -1, since WebAssembly.Memory has no page-wise mprotect). POSIX-
	// native discovery — native returns _POSIX_VERSION ("supported, determined at
	// runtime"), browser returns -1 ("absent") — the honest signal a portable
	// program uses to feature-probe an optional capability (Invariant 4 gated
	// absence). This is the POSIX-native absence signal the #1BK native-only
	// registry declares (`sysconf(_SC_MEMORY_PROTECTION)==-1`).
	if (name == _SC_MEMORY_PROTECTION) {
		extern int __wasilibc_mprotect_host(uintptr_t, uintptr_t, int);
		return __wasilibc_mprotect_host(0, 0, 0) == 0 ? _POSIX_VERSION : -1;
	}
#ifndef __wasilibc_unmodified_upstream
	if (name == _SC_MESSAGE_PASSING) return _POSIX_VERSION;
	if ((name == _SC_MQ_PRIO_MAX || name == _SC_MQ_OPEN_MAX) && __wasilibc_mq_host_supported()) {
		return name == _SC_MQ_PRIO_MAX ? MQ_PRIO_MAX : -1;
	}
#endif

#ifndef __wasilibc_unmodified_upstream
	if (name == _SC_THREAD_PROCESS_SHARED) {
#ifdef __FIREBOX_NO_THREADS__
		return -1;
#else
		/* Independent process memories can share futex storage only when
		 * this instance has a shared mapping window. */
		extern int32_t __wasilibc_shm_file(uint32_t, int, uint64_t, uint64_t *);
		return __wasilibc_shm_file(3 /* PROBE */, -1, 0, 0) == 0 ? _POSIX_VERSION : -1;
#endif
	}
#endif

#ifndef __wasilibc_unmodified_upstream
	if (name == _SC_CPUTIME || name == _SC_THREAD_CPUTIME) {
		__wasi_timestamp_t resolution;
		__wasi_clockid_t id = name == _SC_CPUTIME ?
			__WASI_CLOCKID_PROCESS_CPUTIME_ID : __WASI_CLOCKID_THREAD_CPUTIME_ID;
		return __wasi_clock_res_get(id, &resolution) == 0 ? _POSIX_VERSION : -1;
	}
#endif

	if (name >= sizeof(values)/sizeof(values[0]) || !values[name]) {
		errno = EINVAL;
		return -1;
	} else if (values[name] >= -1) {
		return values[name];
	} else if (values[name] < -256) {
		// firebox#48H: getrlimit(RLIMIT_NOFILE) reads the host fd table.
		struct rlimit lim;
		if (getrlimit(values[name]&16383, &lim))
			return -1;
		if (lim.rlim_cur == RLIM_INFINITY)
			return -1;
		return lim.rlim_cur > LONG_MAX ? LONG_MAX : lim.rlim_cur;
	}

	switch ((unsigned char)values[name]) {
	case VER & 255:
		return _POSIX_VERSION;
	case JT_ARG_MAX & 255:
		return ARG_MAX;
#ifdef __wasilibc_unmodified_upstream // WASI has no mq
	case JT_MQ_PRIO_MAX & 255:
		return MQ_PRIO_MAX;
#endif
	case JT_PAGE_SIZE & 255:
		return PAGE_SIZE;
	case JT_THREAD_STACK_MIN & 255:
		/* Round the compile-time minimum up to the runtime page size. */
		return (PTHREAD_STACK_MIN + PAGE_SIZE - 1) & -PAGE_SIZE;
#if defined(__wasilibc_unmodified_upstream) || defined(__linux__) // the older family has none
	case JT_SEM_VALUE_MAX & 255:
		return SEM_VALUE_MAX;
#endif
	case JT_DELAYTIMER_MAX & 255:
		return DELAYTIMER_MAX;
	case JT_NPROCESSORS_CONF & 255:
	case JT_NPROCESSORS_ONLN & 255:
#ifdef __wasilibc_unmodified_upstream
		unsigned char set[128] = {1};
		int i, cnt;
		__syscall(SYS_sched_getaffinity, 0, sizeof set, set);
		for (i=cnt=0; i<sizeof set; i++)
			for (; set[i]; set[i]&=set[i]-1, cnt++);
		return cnt;
#else
		{
			__wasi_size_t n_cpus = 1;
			int r = __wasi_thread_parallelism(&n_cpus);
			if(r)	// there was an error in the call
				n_cpus = 1;
			return n_cpus;
		}
#endif
	case JT_PHYS_PAGES & 255:
	case JT_AVPHYS_PAGES & 255: ;
		unsigned long long mem;
		struct sysinfo si;
#ifdef __wasilibc_unmodified_upstream
		__lsysinfo(&si);
#else
		/* firebox#25D: sysinfo now answers from the host. Before it existed
		 * this block was compiled out and both names fell through to
		 * `return values[name]`, i.e. the jump-table code JT(8)/JT(9)
		 * (-248/-247) returned as a page count with errno untouched. With no
		 * host source (the browser) the variable is unsupported, which is
		 * -1/EINVAL, the discoverable POSIX form. */
		if (__lsysinfo(&si)) {
			errno = EINVAL;
			return -1;
		}
#endif
		if (!si.mem_unit) si.mem_unit = 1;
		if (name==_SC_PHYS_PAGES) mem = si.totalram;
		else mem = si.freeram + si.bufferram;
		mem *= si.mem_unit;
		mem /= PAGE_SIZE;
		return (mem > LONG_MAX) ? LONG_MAX : mem;
#ifdef _SC_MINSIGSTKSZ
	case JT_MINSIGSTKSZ & 255:
	case JT_SIGSTKSZ & 255: ;
		/* Value from auxv/kernel is only sigfame size. Clamp it
		 * to at least 1k below arch's traditional MINSIGSTKSZ,
		 * then add 1k of working space for signal handler. */
#ifdef __wasilibc_unmodified_upstream
		unsigned long sigframe_sz = __getauxval(AT_MINSIGSTKSZ);
#else
		/* Firebox's auxv has no AT_MINSIGSTKSZ (getauxval.c). */
		unsigned long sigframe_sz = 0;
#endif
		if (sigframe_sz < MINSIGSTKSZ - 1024)
			sigframe_sz = MINSIGSTKSZ - 1024;
		unsigned val = sigframe_sz + 1024;
		if (values[name] == JT_SIGSTKSZ)
			val += SIGSTKSZ - MINSIGSTKSZ;
		return val;
#endif
	case JT_ZERO & 255:
		return 0;
	}
	return values[name];
}
