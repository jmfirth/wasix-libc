#include <unistd.h>
#include <stdlib.h>
#include <errno.h>
#include <stdint.h>

// firebox#QAB: the WebAssembly linear-memory page — the FIXED 64 KiB granularity
// of `memory.grow` / `memory.size`, which is NOT the POSIX page size. sbrk grows
// the heap by calling `__builtin_wasm_memory_grow` (which counts 64 KiB wasm
// pages) and converts page counts to byte addresses via
// `memory_size * WASM_PAGE_SIZE`. This is deliberately decoupled from PAGESIZE
// (the POSIX page, 4096 since #QAB — see <__macro_PAGESIZE.h>): the wasm engine
// only ever grows memory in 64 KiB units, so using the 4096 POSIX page here would
// under-count every grow and mis-compute every byte offset by 16×. dlmalloc's own
// MORECORE granularity is the POSIX page (4096) and is unaffected — sbrk accepts
// any increment and rounds only the actual memory.grow up to this wasm page.
#define WASM_PAGE_SIZE ((uintptr_t)0x10000)
// The number of pages up to `end`, which is not 0. Regions are counted in pages:
// as a 32-bit address, the end of a memory of 4 GiB is 0 (firebox#AZD).
#define PAGES(end) (((end) - 1) / WASM_PAGE_SIZE + 1)

// Linker-defined: marks the start of the heap region in linear memory.
// wasm-ld synthesizes this symbol pointing past the data section. For both
// growable and fixed-size memory layouts, [&__heap_base, memory_size * WASM_PAGE_SIZE)
// is the addressable region available for malloc to manage.
extern unsigned char __heap_base;

// Static break pointer. Initialized lazily on first sbrk call to &__heap_base.
//
// Thread safety: dlmalloc serializes its own sbrk() calls inside its allocator
// lock, so this static is safe in the threaded build for the
// allocator-internal call path. Direct C-level callers that hand out sbrk(0)
// concurrently with dlmalloc-driven sbrk(N) would race; that's the same
// contract upstream wasi-libc had (no thread safety on bare sbrk).
static unsigned char *brk_ptr = NULL;

// firebox#853: end of the region sbrk OWNS, in pages — the addressable memory
// captured at first call, plus pages sbrk itself obtained via memory.grow. sbrk must
// never walk brk_ptr into pages it did not obtain: the HOST also calls
// memory.grow at runtime (e.g. the wasmer dynamic linker reserving
// per-side-module TLS arenas at dlopen, or side-module memory regions), and
// those pages are NOT heap. The previous "fits in addressable memory" check
// (`new_brk <= memory.size * WASM_PAGE_SIZE`) walked brk_ptr straight through such
// foreign regions, so dlmalloc chunks overlapped the dynamic linker's TLS
// arenas — every thread-spawn's TLS-image write then clobbered live heap
// (the firebox#852/#853 in-guest rustc/icu4x corruption: garbage vtable
// funcrefs, "len is 0" metadata decodes, OOB traps). This is the dynamic
// generalization of the #796 static ceiling (`__wasilibc_sbrk_max` confines
// sbrk below ONE region known at startup; `owned_pages` confines it to regions
// sbrk provably obtained, whenever foreign grows happen). On Linux, brk()
// never hands out mmap'd ranges because the kernel arbitrates both
// allocators; in wasm the host's grows are invisible to the guest, so sbrk
// must self-limit and go DISCONTIGUOUS past foreign regions (dlmalloc
// supports non-contiguous MORECORE via add_segment).
static uintptr_t owned_pages = 0;

// firebox#796: optional ceiling for the malloc arena. Default = no cap.
//
// An embedder that shares the single wasm linear memory between its own malloc
// heap AND a separately-managed high region — e.g. blink's wasm64 linear-mapping
// mode, where the guest's address space occupies linear [kSkew, ...) and is
// grown directly via memory.grow — sets this to confine sbrk below that region.
// Without it, once the high region has grown the memory, sbrk's "fits in
// already-addressable memory" branch (below) would walk brk_ptr straight into
// it. A pure ABI addition: left at UINTPTR_MAX it is a no-op, so other wasm
// programs are unaffected.
uintptr_t __wasilibc_sbrk_max = (uintptr_t)-1;

// firebox#AZD: how many bytes sbrk may hand out in all, and how many it has.
// setrlimit(RLIMIT_DATA / RLIMIT_AS) sets the first. Not an address: after a
// large mmap the heap goes on above it, and a limit is on the amount.
__attribute__((__visibility__("hidden")))
uintptr_t __wasilibc_sbrk_limit = (uintptr_t)-1;
static uintptr_t handed_out = 0;

// Bare-bones implementation of sbrk.
//
// Firebox patch (wasix-libc 0021, ownership model since firebox#853): walks a
// static brk_ptr through the region sbrk OWNS (initial memory captured at
// first call + pages obtained by sbrk's own memory.grow calls) instead of
// through all addressable memory. memory.grow is invoked when brk_ptr would
// exceed the owned region. The original 0021 motivation is preserved: for
// binaries declaring fixed-size shared memory (`(memory N N shared)`),
// memory.grow always fails, and the initial owned region [&__heap_base,
// memory.size * WASM_PAGE_SIZE) — captured before anything else can grow — is what
// makes malloc work there at all.
void *sbrk(intptr_t increment) {
    // Lazy init: first call sets brk to __heap_base and captures the initial
    // addressable region as sbrk-owned. This runs from libc startup
    // (preopen-init constructor's first malloc), before any dlopen or other
    // runtime host-side grow can have happened, so everything addressable at
    // this point is link/load-time layout: data, stacks, and the initial
    // heap arena.
    if (brk_ptr == NULL) {
        brk_ptr = &__heap_base;
        owned_pages = __builtin_wasm_memory_size(0);
    }

    // sbrk(0) returns the current break pointer.
    if (increment == 0) {
        return brk_ptr;
    }

    // We don't support shrinking. dlmalloc's failure-recovery paths
    // (malloc.c:4146 etc.) call MORECORE(-N) to release a partial allocation;
    // returning -1 with errno=ENOMEM is the correct response — dlmalloc treats
    // it as "couldn't release" and continues without releasing.
    if (increment < 0) {
        errno = ENOMEM;
        return (void *)-1;
    }

    // Note vs upstream: dlmalloc's sys_alloc (malloc.c:4109-4119) calls sbrk(0)
    // then page-aligns and may call sbrk with a non-page-aligned increment.
    // The upstream sbrk aborted on non-page-aligned increments because its
    // brk-from-memory.grow model required them. Our static-brk model only
    // needs page alignment when actually invoking memory.grow (computed via
    // `pages_needed`), not for the brk_ptr advance itself, so non-page-aligned
    // increments are now permitted.

    uintptr_t size = (uintptr_t)increment;
    uintptr_t limit = __atomic_load_n(&__wasilibc_sbrk_limit, __ATOMIC_RELAXED);
    if (handed_out > limit || size > limit - handed_out) {
        errno = ENOMEM;
        return (void *)-1;
    }

    for (;;) {
        // Integers on purpose. As `brk_ptr + increment` the sum may not wrap by
        // the rules of C, and clang 22 dropped the test for it: one refused
        // malloc that would have ended past 4 GiB left the break in the middle
        // of the live heap, and the next small blocks overwrote it.
        uintptr_t base = (uintptr_t)brk_ptr, end = base + size;
        uintptr_t have = owned_pages;
        if (end <= base || PAGES(end) > owned_pages) {
            // firebox#853: when a foreign grow (dynamic linker / embedder)
            // happened since our last one, the pages after ours belong to
            // someone else. The block then starts a fresh region behind them
            // (dlmalloc treats the jump as a new segment), and the tail of the
            // old region is abandoned.
            have = __builtin_wasm_memory_size(0);
            if (have != owned_pages) {
                base = have * WASM_PAGE_SIZE;
                end = base + size;
            }
        }

        // Refused before anything has grown, so a refusal changes nothing.
        // firebox#842: `end <= base` is a block that would pass the end of the
        // address space (dlmalloc would write outside memory), or end there:
        // the break would be NULL. The base is 0 when a 32-bit memory has all
        // its 65,536 pages. firebox#796: and nothing passes the embedder's
        // ceiling, wherever the block starts.
        if (base == 0 || end <= base ||
            end > __atomic_load_n(&__wasilibc_sbrk_max, __ATOMIC_RELAXED)) {
            errno = ENOMEM;
            return (void *)-1;
        }

        if (PAGES(end) > have) {
            uintptr_t more = PAGES(end) - have;
            uintptr_t got = __builtin_wasm_memory_grow(0, more);
            if (got == SIZE_MAX) {
                // Fixed-size memory or genuinely out of memory.
                errno = ENOMEM;
                return (void *)-1;
            }
            owned_pages = got + more;
            if (got != have) {
                // A foreign grow came between the two calls above. The new
                // pages are ours, but not where the block was to go: try again
                // from their start.
                brk_ptr = (unsigned char *)(got * WASM_PAGE_SIZE);
                continue;
            }
        }
        brk_ptr = (unsigned char *)end;
        handed_out += size;
        return (void *)base;
    }
}
