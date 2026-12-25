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

// The break. Set to &__heap_base by the first call.
//
// Any thread may call sbrk at any time: malloc's, the program's own, and the
// host, which moves the break past what it reserves (dlopen, a new thread). No
// lock: the host could wait for ever for one whose holder it has stopped, and a
// fork child for one whose holder is not in the child. Instead both
// values below only ever rise, and one thing always holds: when the break is
// below the end of the owned region, all between them is sbrk's. So a new region
// moves the break first and the end second, and a block is taken by reading the
// break first and the end second, and then moving the break only if it is still
// the one that was read (firebox#AZD).
static uintptr_t brk_addr = 0;

// firebox#853: end of the region sbrk OWNS, in pages — the addressable memory
// captured at first call, plus pages sbrk itself obtained via memory.grow. sbrk must
// never walk the break into pages it did not obtain: the HOST also calls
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

// firebox#AZD: how many bytes the heap and mappings may have in all, and how many
// sbrk has handed out.
// setrlimit(RLIMIT_DATA / RLIMIT_AS) sets the first. Not an address: after a
// large mmap and munmap the heap goes on above it, and a limit is on the amount.
__attribute__((__visibility__("hidden")))
uintptr_t __wasilibc_sbrk_limit = (uintptr_t)-1;
static uintptr_t handed_out = 0;
// What mmap's mappings hold; mman.c counts it. It is part of the same amount.
__attribute__((__visibility__("hidden")))
uintptr_t __wasilibc_mapped = 0;

static uintptr_t current_break(void) {
    uintptr_t brk = __atomic_load_n(&brk_addr, __ATOMIC_SEQ_CST);
    if (brk == 0) {
        // The first call captures all addressable memory as sbrk-owned. It comes
        // from libc startup (preopen-init constructor's first malloc), before any
        // dlopen or other runtime host-side grow can have happened, so everything
        // addressable at this point is link/load-time layout: data, stacks, and
        // the initial heap arena.
        uintptr_t none = 0;
        __atomic_compare_exchange_n(&owned_pages, &none, __builtin_wasm_memory_size(0),
                                    0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
        if (__atomic_compare_exchange_n(&brk_addr, &brk, (uintptr_t)&__heap_base,
                                        0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST))
            brk = (uintptr_t)&__heap_base;
    }
    return brk;
}

// sbrk(size), size > 0, for a block that starts at a multiple of `align`, a power
// of 2. In one step, so that a refusal doesn't keep the padding and nobody gets in
// between: malloc uses it (dlmalloc.c).
//
// Firebox patch (wasix-libc 0021, ownership model since firebox#853): walks the
// break through the region sbrk OWNS (initial memory captured at first call +
// pages obtained by sbrk's own memory.grow calls) instead of through all
// addressable memory. memory.grow is invoked when the break would exceed the
// owned region. The original 0021 motivation is preserved: for binaries declaring
// fixed-size shared memory (`(memory N N shared)`), memory.grow always fails, and
// the initial owned region [&__heap_base, memory.size * WASM_PAGE_SIZE) — captured
// before anything else can grow — is what makes malloc work there at all.
__attribute__((__visibility__("hidden")))
void *__wasilibc_sbrk_aligned(uintptr_t size, uintptr_t align) {
    // Counted before it is taken, so that two threads don't pass the limit together,
    // and only if it fits: a request past the limit must not use up the room of others.
    uintptr_t limit = __atomic_load_n(&__wasilibc_sbrk_limit, __ATOMIC_RELAXED);
    uintptr_t before = __atomic_load_n(&handed_out, __ATOMIC_RELAXED);
    do {
        uintptr_t used = before + __atomic_load_n(&__wasilibc_mapped, __ATOMIC_RELAXED);
        if (limit != (uintptr_t)-1 && (used > limit || size > limit - used)) {
            errno = ENOMEM;
            return (void *)-1;
        }
    } while (!__atomic_compare_exchange_n(&handed_out, &before, before + size, 0,
                                          __ATOMIC_RELAXED, __ATOMIC_RELAXED));

    for (;;) {
        uintptr_t brk = current_break();
        uintptr_t owned = __atomic_load_n(&owned_pages, __ATOMIC_SEQ_CST);
        // Integers on purpose. With pointers the sum may not wrap by the rules of
        // C, and clang 22 dropped the test for it: one refused malloc that would
        // have ended past 4 GiB left the break in the middle of the live heap,
        // and the next small blocks overwrote it.
        uintptr_t base = (brk + align - 1) & -align, end = base + size;
        uintptr_t have = owned;
        if (end <= base || PAGES(end) > owned) {
            // firebox#853: when a foreign grow (dynamic linker / embedder)
            // happened since our last one, the pages after ours belong to
            // someone else. The block then starts a fresh region behind them
            // (dlmalloc treats the jump as a new segment), and the tail of the
            // old region is abandoned.
            have = __builtin_wasm_memory_size(0);
            if (have != owned) {
                base = have * WASM_PAGE_SIZE;
                end = base + size;
            }
        }

        // Refused before anything has grown, so a refusal changes nothing.
        // firebox#842: `end <= base` is a block that would pass the end of the
        // address space (dlmalloc would write outside memory), or end there:
        // the break would be 0. The base is 0 when a 32-bit memory has all its
        // 65,536 pages. firebox#796: and nothing passes the embedder's ceiling,
        // wherever the block starts.
        if (base == 0 || end <= base ||
            end > __atomic_load_n(&__wasilibc_sbrk_max, __ATOMIC_RELAXED)) goto refuse;

        if (PAGES(end) <= have) {
            if (__atomic_compare_exchange_n(&brk_addr, &brk, end, 0,
                                            __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST))
                return (void *)base;
            continue;
        }

        uintptr_t more = PAGES(end) - have;
        uintptr_t got = __builtin_wasm_memory_grow(0, more);
        // Fixed-size memory or genuinely out of memory.
        if (got == SIZE_MAX) goto refuse;
        // The new pages are ours alone. They continue the owned region, or they
        // start one of their own. Then again from the top: the block fits now,
        // unless someone else grew or took memory in between. (When two threads each
        // start a region, the break can pass the first one before it is used. Its
        // pages are then lost.)
        uintptr_t top = got + more, last = got;
        if (__atomic_compare_exchange_n(&owned_pages, &last, top, 0,
                                        __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST))
            continue;
        while (brk < got * WASM_PAGE_SIZE &&
               !__atomic_compare_exchange_n(&brk_addr, &brk, got * WASM_PAGE_SIZE, 0,
                                            __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {}
        while (last < top &&
               !__atomic_compare_exchange_n(&owned_pages, &last, top, 0,
                                            __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {}
    }

refuse:
    __atomic_fetch_sub(&handed_out, size, __ATOMIC_RELAXED);
    errno = ENOMEM;
    return (void *)-1;
}

// Any increment is fine, a multiple of the page or not. sbrk(0) returns the
// current break. Shrinking isn't supported. Weak, because a static program may
// have a function of this name: malloc doesn't call this one.
__attribute__((__weak__))
void *sbrk(intptr_t increment) {
    if (increment == 0) {
        return (void *)current_break();
    }
    if (increment < 0) {
        errno = ENOMEM;
        return (void *)-1;
    }
    return __wasilibc_sbrk_aligned((uintptr_t)increment, 1);
}
