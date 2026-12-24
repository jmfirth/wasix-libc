// This file is a wrapper around malloc.c, which is the upstream source file.
// It sets configuration flags and controls which symbols are exported.
//
// firebox-trace alloc subsystem instrumentation lives in this file. See the
// block at the bottom (after `#include "malloc.c"`) for the machinery and
// the public wrappers below for the call sites. The Rust counterpart is in
// `crates/firebox-trace/src/lib.rs` in the firebox repo; subsystem IDs MUST
// match. Design: `docs/architecture/firebox-trace.md` (firebox repo).
//
// Activation: FIREBOX_TRACE=alloc (and optionally FIREBOX_TRACE_FILE=/path).
// Disabled-path cost: one atomic load + branch (negligible).

#include <stddef.h>
#include <malloc.h>
#include <time.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <stdlib.h>
#include <stdint.h>

// __WASILIBC_BUILDING_LIBC hides POSIX function declarations from the libc's
// own headers. Forward-declare what we need; the linker finds these in the
// other libc TUs (write.c, open.c) within the same libc.a.
extern long write(int fd, const void *buf, unsigned long count);
extern int open(const char *path, int flags, ...);

// Define configuration macros for dlmalloc.

// WebAssembly doesn't have mmap-style memory allocation.
#define HAVE_MMAP 0

// WebAssembly doesn't support shrinking linear memory.
#define MORECORE_CANNOT_TRIM 1

// firebox#WAV: our sbrk is NOT contiguous. Others grow the same linear memory
// (the mman reservation allocator, the dynamic linker, its TLS arenas), and
// sbrk's #853 ownership model answers by starting a fresh region past their
// pages, so two successive sbrk calls can return non-adjacent ranges. dlmalloc's
// contiguous mode assumes they cannot: when an sbrk fails to extend the top
// segment, its "cope with partial failure" path calls sbrk again and adds that
// size to the FIRST range without checking where the second one landed. It then
// believes it owns memory between the two ranges, which here was a pymalloc
// arena from mmap, and hands it out (linux-family CPython heap corruption,
// firebox#WAV). MORECORE_CONTIGUOUS 0 is dlmalloc's documented setting for a
// non-contiguous MORECORE: every segment is its own sbrk(n), and adjacent
// segments still merge in sys_alloc.
#define MORECORE_CONTIGUOUS 0

// firebox#7KH: detected corruption must terminate with SIGABRT, including
// while dlmalloc holds its lock. Neither raw write nor libc's abort path
// allocates; avoid stdio here because it can re-enter the damaged allocator.
// The upstream corruption, usage-error and assertion actions all use ABORT.
static _Noreturn void dlmalloc_abort(void) {
    static const char message[] = "malloc(): heap corruption or invalid pointer\n";
    (void)write(2, message, sizeof(message) - 1);
    abort();
}
#define ABORT dlmalloc_abort()

// If threads are enabled, enable support for threads.
#ifdef _REENTRANT
#define USE_LOCKS 1
#endif

// Make malloc deterministic.
#define LACKS_TIME_H 1

// Disable malloc statistics generation to reduce code size.
#define NO_MALLINFO 1
#define NO_MALLOC_STATS 1

// Align malloc regions to 16, to avoid unaligned SIMD accesses.
#define MALLOC_ALIGNMENT 16

// Declare errno values used by dlmalloc. We define them like this to avoid
// putting specific errno values in the ABI.
#ifndef __linux__
extern const int __ENOMEM;
#define ENOMEM __ENOMEM
extern const int __EINVAL;
#define EINVAL __EINVAL
#else
// firebox#B16 L4b: the linux family's errno values ARE its ABI (musl's).
#include <errno.h>
#endif

// Define USE_DL_PREFIX so that we leave dlmalloc's names prefixed with 'dl'.
// We define them as "static", and we wrap them with public names below. This
// serves two purposes:
//
// One is to make it easy to control which symbols are exported; dlmalloc
// defines several non-standard functions and we wish to explicitly control
// which functions are part of our public-facing interface.
//
// The other is to protect against compilers optimizing based on the assumption
// that they know what functions with names like "malloc" do. Code in the
// implementation will call functions like "dlmalloc" and assume it can use
// the resulting pointers to access the metadata outside of the nominally
// allocated objects. However, if the function were named "malloc", compilers
// might see code like that and assume it has undefined behavior and can be
// optimized away. By using "dlmalloc" in the implementation, we don't need
// -fno-builtin to avoid this problem.
#define USE_DL_PREFIX 1
#define DLMALLOC_EXPORT static inline

// This isn't declared with DLMALLOC_EXPORT so make it static explicitly.
static size_t dlmalloc_usable_size(void*);

// firebox#AZD: malloc's segments start and end aligned, also after the program's
// own sbrk(3). dlmalloc aligns the start of an odd one but not its size, whose
// low bits are flags: the top then counted as in use, freed blocks no longer
// merged with it (growing blocks, each freed at once, took 300 times their
// size), and add_segment wrote past the end, into what sbrk gave the program.
// MORECORE(0) is the end of the block malloc got last, not the break, which
// another thread's sbrk may have moved on. Called under the global lock.
extern __attribute__((__visibility__("hidden"))) void *__wasilibc_sbrk_aligned(uintptr_t size, uintptr_t align);
static void *aligned_sbrk(ptrdiff_t n) {
    static char *end;
    if (n == 0) return end;
    char *p = __wasilibc_sbrk_aligned(n, MALLOC_ALIGNMENT);
    if (p != (char *)-1) end = p + n;
    return p;
}
#define MORECORE aligned_sbrk

// Include the upstream dlmalloc's malloc.c.
#include "malloc.c"

// firebox#ZKA: fork() holds the allocator across the copy, as musl and glibc do.
//
// fork() in a threaded process (musl's fork.c, `need_locks`) calls
// __malloc_atfork(-1) after the other libc fork locks, then _Fork, then
// __malloc_atfork(0) in the parent and (1) in the child. musl's own allocators
// define it; dlmalloc did not, so the weak no-op in fork.c answered and nothing
// stopped another thread being inside malloc while the memory was copied. The
// child then inherited a spin lock no thread of its own would ever release, or
// a heap that thread was midway through editing. MEASURED on a thin main over
// the threads/noneh provider: one sibling thread looping malloc/free hangs the
// FIRST child in 3 of 3 runs, and serializing those calls against fork through
// an application mutex taken in a pthread_atfork prepare handler makes 50 of 50
// children run. Blink on wasm forks with live threads on every guest
// fork/vfork, which is how Claude Code's tool spawns hung.
//
// Order: gm's mutex, then the global one, the order sys_alloc nests them in.
// The child re-initialises both (the forking thread owns them there, and it is
// the child's only thread), which is upstream dlmalloc's own LOCK_AT_FORK
// post_fork_child. Upstream registers those through pthread_atfork instead;
// that would run them BEFORE the application's prepare handlers, which may
// themselves allocate, so they hang off musl's internal hook as mallocng does.
__attribute__((__visibility__("hidden"))) void __malloc_atfork(int who) {
#if USE_LOCKS
  if (who < 0) {
    ACQUIRE_LOCK(&gm->mutex);
    ACQUIRE_MALLOC_GLOBAL_LOCK();
  } else if (who == 0) {
    RELEASE_MALLOC_GLOBAL_LOCK();
    RELEASE_LOCK(&gm->mutex);
  } else {
    INITIAL_LOCK(&malloc_global_mutex);
    INITIAL_LOCK(&gm->mutex);
  }
#else
  (void)who;
#endif
}

// =============================================================================
// firebox-trace alloc subsystem.
//
// Compile-time gated: when FIREBOX_TRACE_ENABLED is undefined (the default
// for production wasix-libc builds), the entire trace machinery — env-var
// parsing, fd setup, format buffer, write call, and re-entrancy guard —
// compiles out completely and the FIREBOX_TRACE() macro becomes a no-op.
// libc.a in default builds carries zero allocator-instrumentation cost.
//
// Enable with `bash scripts/wasix-libc/build.sh --pic --trace` (which
// adds -DFIREBOX_TRACE_ENABLED to CFLAGS) for forensic builds. Subsystem
// IDs and the FIREBOX_TRACE macro are mirrored on the Rust side at
// `crates/firebox-trace/src/lib.rs` (firebox repo) — both files are read
// by the same FIREBOX_TRACE env var; if the bits drift, filtering breaks.
//
// CRITICAL (when enabled): firebox_trace_emit() must NOT call malloc/free.
// vsnprintf can call malloc internally for wide-format conversions; the
// in_emit guard short-circuits the recursive FIREBOX_TRACE call so we
// don't blow the stack. Output goes through raw write(2) which is atomic
// per-call and bypasses stdio buffering (which would itself malloc).
// =============================================================================

#ifdef FIREBOX_TRACE_ENABLED

#define FIREBOX_TRACE_TRAP       (1u << 0)
#define FIREBOX_TRACE_ALLOC      (1u << 1)
#define FIREBOX_TRACE_PANIC      (1u << 2)
#define FIREBOX_TRACE_SYSCALL    (1u << 3)
#define FIREBOX_TRACE_DYNLINK    (1u << 4)
#define FIREBOX_TRACE_THREAD     (1u << 5)
#define FIREBOX_TRACE_PROCMACRO  (1u << 6)
#define FIREBOX_TRACE_VFS        (1u << 7)
#define FIREBOX_TRACE_IMAGE      (1u << 8)
#define FIREBOX_TRACE_CACHE      (1u << 9)

// firebox#320: state below is intentionally NOT thread-local. The trace
// machinery is called from within aligned_alloc — including the very first
// aligned_alloc inside __wasix_init_tls, which runs BEFORE TLS storage is
// set up. Any __thread access in this code path writes through __tls_base=0,
// landing in the data section and corrupting unrelated state (manifested as
// downstream EISDIR/exit-21 errors during cargo→rustc subprocess spawn).
// Per Linux glibc convention: allocator instrumentation must not depend on
// TLS. Re-entrancy is handled by atomic CAS; thread identity comes from
// __wasi_thread_id (a syscall, bootstrap-safe).

static unsigned int firebox_trace_mask = FIREBOX_TRACE_TRAP;
static int firebox_trace_fd = 2; // stderr
static unsigned long long firebox_trace_start_ns = 0;
// firebox#320: re-entrancy guard MUST NOT use __thread. The instrumentation
// fires from inside aligned_alloc(), which is itself called by __wasix_init_tls
// — the function that sets up TLS. Reading/writing __thread variables before
// TLS is initialized writes through __tls_base=0, landing at low data-section
// addresses and corrupting whatever lives there (manifested as exit 21 EISDIR
// downstream during cargo→rustc subprocess startup).
//
// Linux glibc solves this same class of bootstrap-order bug by keeping
// allocator-internal state non-TLS (lock primitive + per-arena pointer); we
// follow the same convention. Cost: a single atomic compare-and-swap per emit
// (already on a "should we trace" branch). Recursion within the same thread
// returns immediately (CAS fails). Concurrent emits from different threads
// serialize through the same flag — a debug-feature trade-off where we
// occasionally miss interleaved events but never corrupt program state.
static int firebox_trace_in_emit = 0;

static unsigned long long firebox_trace_now_ns(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0;
    return (unsigned long long)ts.tv_sec * 1000000000ull
         + (unsigned long long)ts.tv_nsec;
}

static const char* firebox_trace_subsys_name(unsigned int subsys) {
    switch (subsys) {
        case FIREBOX_TRACE_TRAP:      return "trap";
        case FIREBOX_TRACE_ALLOC:     return "alloc";
        case FIREBOX_TRACE_PANIC:     return "panic";
        case FIREBOX_TRACE_SYSCALL:   return "syscall";
        case FIREBOX_TRACE_DYNLINK:   return "dynlink";
        case FIREBOX_TRACE_THREAD:    return "thread";
        case FIREBOX_TRACE_PROCMACRO: return "procmacro";
        case FIREBOX_TRACE_VFS:       return "vfs";
        case FIREBOX_TRACE_IMAGE:     return "image";
        case FIREBOX_TRACE_CACHE:     return "cache";
        default:                      return "unknown";
    }
}

static unsigned int firebox_trace_parse_token(const char* tok, size_t len) {
    #define M(name, bit) \
        if (len == sizeof(name)-1 && memcmp(tok, name, len) == 0) return (bit)
    M("trap",      FIREBOX_TRACE_TRAP);
    M("alloc",     FIREBOX_TRACE_ALLOC);
    M("panic",     FIREBOX_TRACE_PANIC);
    M("syscall",   FIREBOX_TRACE_SYSCALL);
    M("dynlink",   FIREBOX_TRACE_DYNLINK);
    M("thread",    FIREBOX_TRACE_THREAD);
    M("procmacro", FIREBOX_TRACE_PROCMACRO);
    M("vfs",       FIREBOX_TRACE_VFS);
    M("image",     FIREBOX_TRACE_IMAGE);
    M("cache",     FIREBOX_TRACE_CACHE);
    #undef M
    return 0;
}

__attribute__((constructor))
static void firebox_trace_init(void) {
    firebox_trace_start_ns = firebox_trace_now_ns();

    const char* env = getenv("FIREBOX_TRACE");
    if (env) {
        unsigned int mask = FIREBOX_TRACE_TRAP;
        const char* p = env;
        while (*p) {
            const char* end = p;
            while (*end && *end != ',') end++;
            mask |= firebox_trace_parse_token(p, (size_t)(end - p));
            p = (*end) ? end + 1 : end;
        }
        firebox_trace_mask = mask;
    }

    const char* path = getenv("FIREBOX_TRACE_FILE");
    if (path && *path) {
        int fd = open(path, O_WRONLY | O_CREAT | O_APPEND, 0644);
        if (fd >= 0) firebox_trace_fd = fd;
    }
}

// firebox#320: tid is now the WASIX thread ID via __wasi_thread_id syscall.
// Bootstrap-safe (no TLS dependency). Replaces the __thread firebox_trace_tid
// that tripped during pre-TLS-init alloc events fired from inside
// __wasix_init_tls's own aligned_alloc.
#include <wasi/api.h>

static unsigned int firebox_trace_my_tid(void) {
    __wasi_tid_t tid = 0;
    (void)__wasi_thread_id(&tid);  // ignore errno; tid stays 0 on failure
    return (unsigned int)tid;
}

static void firebox_trace_emit(unsigned int subsys, const char* component,
                                const char* fmt, ...) {
    // firebox#320: bootstrap-safe re-entrancy guard via atomic CAS instead of
    // __thread. CAS fails if any thread is already in emit; that thread (or
    // any other) returns immediately. Recursion within the same thread also
    // returns. The cost is occasional missed events under multi-thread
    // contention — acceptable for a debug feature, and far better than the
    // pre-TLS-init memory corruption that __thread caused.
    int expected = 0;
    if (!__atomic_compare_exchange_n(&firebox_trace_in_emit, &expected, 1,
                                      0,  // weak=false
                                      __ATOMIC_ACQUIRE,
                                      __ATOMIC_RELAXED)) {
        return;
    }

    char buf[512];
    unsigned long long now = firebox_trace_now_ns() - firebox_trace_start_ns;
    unsigned long long secs = now / 1000000000ull;
    unsigned long us = (unsigned long)((now / 1000ull) % 1000000ull);

    int n = snprintf(buf, sizeof(buf),
                     "[firebox-trace %s %s %07llu.%06lu t-%u] ",
                     firebox_trace_subsys_name(subsys), component,
                     secs, us, firebox_trace_my_tid());
    if (n < 0 || (size_t)n >= sizeof(buf)) {
        __atomic_store_n(&firebox_trace_in_emit, 0, __ATOMIC_RELEASE);
        return;
    }

    va_list ap;
    va_start(ap, fmt);
    int body = vsnprintf(buf + n, sizeof(buf) - (size_t)n, fmt, ap);
    va_end(ap);
    if (body < 0) {
        __atomic_store_n(&firebox_trace_in_emit, 0, __ATOMIC_RELEASE);
        return;
    }

    size_t total = (size_t)n + (size_t)body;
    if (total >= sizeof(buf)) total = sizeof(buf) - 1;
    if (total == 0 || buf[total - 1] != '\n') {
        if (total < sizeof(buf)) buf[total++] = '\n';
        else buf[sizeof(buf) - 1] = '\n';
    }

    // Raw write(2): atomic per-call up to PIPE_BUF, no stdio buffering
    // (which would itself malloc and re-enter us).
    (void)write(firebox_trace_fd, buf, total);

    __atomic_store_n(&firebox_trace_in_emit, 0, __ATOMIC_RELEASE);
}

#define FIREBOX_TRACE(subsys, component, ...) do { \
    if (__builtin_expect((firebox_trace_mask & (subsys)) != 0, 0)) { \
        firebox_trace_emit((subsys), (component), __VA_ARGS__); \
    } \
} while (0)

#else  // !FIREBOX_TRACE_ENABLED

// Production build: trace machinery elided.  Subsystem IDs are still defined
// at zero so any consumer that references them outside of FIREBOX_TRACE()
// expressions still compiles cleanly, but the macro itself drops all args
// without evaluation, including any side-effects in format args.  The
// optimizer eliminates the entire call.
#define FIREBOX_TRACE_TRAP       0u
#define FIREBOX_TRACE_ALLOC      0u
#define FIREBOX_TRACE_PANIC      0u
#define FIREBOX_TRACE_SYSCALL    0u
#define FIREBOX_TRACE_DYNLINK    0u
#define FIREBOX_TRACE_THREAD     0u
#define FIREBOX_TRACE_PROCMACRO  0u
#define FIREBOX_TRACE_VFS        0u
#define FIREBOX_TRACE_IMAGE      0u
#define FIREBOX_TRACE_CACHE      0u

#define FIREBOX_TRACE(subsys, component, ...) ((void)0)

#endif  // FIREBOX_TRACE_ENABLED

// =============================================================================
// Public allocator entry points — wrap the static dlmalloc/dlfree/etc and
// emit alloc-subsystem trace lines on every call.
//
// Note: clang's __builtin_return_address(0) is unsupported on non-Emscripten
// wasm32 targets, so we omit the caller PC. The `component` field
// distinguishes which entry point (malloc / free / calloc / etc.) was hit;
// size + ptr correlation against VecCache::drop chunk-corruption events is
// the load-bearing signal for #293 L9.
// =============================================================================

void *malloc(size_t size) {
    void *p = dlmalloc(size);
    FIREBOX_TRACE(FIREBOX_TRACE_ALLOC, "wasix-libc/malloc",
                  "size=%zu ptr=%p", size, p);
    return p;
}

void free(void *ptr) {
    FIREBOX_TRACE(FIREBOX_TRACE_ALLOC, "wasix-libc/free", "ptr=%p", ptr);
    dlfree(ptr);
}

void *calloc(size_t nmemb, size_t size) {
    void *p = dlcalloc(nmemb, size);
    FIREBOX_TRACE(FIREBOX_TRACE_ALLOC, "wasix-libc/calloc",
                  "nmemb=%zu size=%zu ptr=%p", nmemb, size, p);
    return p;
}

void *realloc(void *ptr, size_t size) {
    void *p = dlrealloc(ptr, size);
    FIREBOX_TRACE(FIREBOX_TRACE_ALLOC, "wasix-libc/realloc",
                  "old=%p size=%zu ptr=%p", ptr, size, p);
    return p;
}

int posix_memalign(void **memptr, size_t alignment, size_t size) {
    int rc = dlposix_memalign(memptr, alignment, size);
    FIREBOX_TRACE(FIREBOX_TRACE_ALLOC, "wasix-libc/posix_memalign",
                  "align=%zu size=%zu rc=%d ptr=%p",
                  alignment, size, rc,
                  (rc == 0 && memptr) ? *memptr : (void*)0);
    return rc;
}

void* aligned_alloc(size_t alignment, size_t bytes) {
    void *p = dlmemalign(alignment, bytes);
    FIREBOX_TRACE(FIREBOX_TRACE_ALLOC, "wasix-libc/aligned_alloc",
                  "align=%zu size=%zu ptr=%p", alignment, bytes, p);
    return p;
}

size_t malloc_usable_size(void *ptr) {
    return dlmalloc_usable_size(ptr);
}

// Define these to satisfy musl references.
void *__libc_malloc(size_t) __attribute__((alias("malloc")));
void __libc_free(void *) __attribute__((alias("free")));
void *__libc_calloc(size_t nmemb, size_t size) __attribute__((alias("calloc")));
