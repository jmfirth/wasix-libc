#ifndef __wasilibc___wasilibc_rlimit_h
#define __wasilibc___wasilibc_rlimit_h

#include <stdint.h>
#include <sys/resource.h>

// firebox#KZ1: wasix-internal glue between setrlimit()/getrlimit() and the
// sbrk() malloc-arena ceiling. This declares the two symbols the rlimit
// implementation shares across translation units so no source has to spell out
// a bare `extern` of its own (which would silently drift from the definition).

// The upper bound sbrk() will grow the malloc arena to, defined in
// libc-bottom-half/sources/sbrk.c. sbrk() returns -1/ENOMEM once the break
// would move past this address, so dlmalloc (MORECORE-only, HAVE_MMAP == 0)
// fails an allocation cleanly with ENOMEM at the ceiling instead of trapping on
// an over-grow. Default is UINTPTR_MAX (= no ceiling); embedders (blink's
// wasm64 linear-mapping mode, firebox#796/#853) and now setrlimit(RLIMIT_DATA/
// RLIMIT_AS) lower it. See sbrk.c for the ownership/growth model.
extern uintptr_t __wasilibc_sbrk_max;

// Fill *rlim with the limits last stored by setrlimit() for `resource`, or
// {RLIM_INFINITY, RLIM_INFINITY} if the process never set that resource.
// `resource` must already be range-checked (0 <= resource < RLIM_NLIMITS).
// Defined in setrlimit.c, which owns the process rlimit table.
void __wasilibc_get_stored_rlimit(int resource, struct rlimit *rlim);

#ifndef __wasilibc_unmodified_upstream
#ifdef __wasm64__
#define RLIMIT_WASIX_MODULE "wasix_64v1"
#else
#define RLIMIT_WASIX_MODULE "wasix_32v1"
#endif
extern int32_t __wasilibc_mq_rlimit(const uint64_t *set, uint64_t *get)
	__attribute__((__import_module__(RLIMIT_WASIX_MODULE), __import_name__("mq_rlimit")));

#ifdef __linux__ // firebox#QM6: legacy frozen (#B16 RET, firebox#9VQ)
// firebox#QM6: RLIMIT_STACK is the host's, as RLIMIT_NOFILE is: the host gives
// the next image a main stack of the soft limit at exec, so the limit has to
// outlive this image's memory, and the host knows the stack the running image
// has, which getrlimit must not overstate. Both return a __wasi_errno_t;
// resource_get_stack writes out[0] = soft, out[1] = hard. Raw imports, not
// exported wrappers, so the shared libc's export table does not grow.
extern int32_t __wasilibc_resource_get_stack(uint64_t *out)
	__attribute__((__import_module__(RLIMIT_WASIX_MODULE), __import_name__("resource_get_stack")));
extern int32_t __wasilibc_resource_set_stack(int64_t soft, int64_t hard)
	__attribute__((__import_module__(RLIMIT_WASIX_MODULE), __import_name__("resource_set_stack")));
#endif
#endif

#endif
