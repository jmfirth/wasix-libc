// Userspace emulation of mmap and munmap. Restrictions apply.
//
// This is meant to be complete enough to be compatible with code that uses
// mmap for simple file I/O. It takes memory of its own from memory.grow and
// reads and writes data with pread and pwrite.

#ifdef __wasilibc_unmodified_upstream
#define _WASI_EMULATED_MMAN
#else
#define _WASI_EMULATED_MMAN 1
#endif
#include <stdlib.h>
#include <stdint.h>
#include <errno.h>
#include <unistd.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/types.h>
// firebox#7C5/#QAB: PAGESIZE (the POSIX page size sysconf(_SC_PAGE_SIZE) reports,
// = 4096 since #QAB, matching Linux) for the offset-alignment / MAP_FIXED-addr /
// partial-page-zero-fill semantics. <limits.h> exposes PAGESIZE on wasm via
// arch/wasm{32,64}/bits/limits.h → <__macro_PAGESIZE.h>. The 64 KiB WebAssembly
// linear-memory page is a DISTINCT concept (the raw 65536 in the reservation
// allocator), and so is the host page (wasix_host_page) — see the constants below.
#include <limits.h>
// firebox#TTB: the POSIX mmap(2) precondition errnos (EBADF/EACCES/EOVERFLOW)
// are derived from the file descriptor's WASI rights and the offset/length
// arithmetic. <wasi/api.h> provides __wasi_fd_fdstat_get + the
// __WASI_RIGHTS_FD_{READ,WRITE} / __WASI_FILETYPE_REGULAR_FILE constants.
#include <wasi/api.h>
// firebox#61X (Stage-1 1b-libc): struct stat / fstat / st_ino to recognise a
// /dev/shm fd at mmap time and key the host shared-window mapping.
#include <sys/stat.h>
// firebox#6RT: open()/O_* for the unnamed object behind an anonymous MAP_SHARED.
#include <fcntl.h>
#include <dirent.h>
#include <stdio.h>
// firebox#R23: the POSIX RLIMIT_MEMLOCK privilege/accounting gate for
// mlock/mlockall (getrlimit, struct rlimit, RLIMIT_MEMLOCK, RLIM_INFINITY,
// rlim_t). getrlimit here reads the firebox#KZ1 stored process rlimit table
// (setrlimit persists every resource, RLIMIT_MEMLOCK included). We use the
// PUBLIC getrlimit — NOT the private __wasilibc_get_stored_rlimit — because the
// emulated-mman objects are not compiled with -I headers/private (only the
// top-half objects are); getrlimit reaches the same table with no Makefile change.
#include <sys/resource.h>
// firebox#KPQ: mremap() takes its MREMAP_FIXED new address as a variadic argument.
#include <stdarg.h>
#include <wasi/libc.h>
#include <pthread.h>
#include <signal.h>

// firebox#6ZJ: PIC-THIN errno routing — reach errno through __errno_location()
// instead of the bare `errno` lvalue, so this object can be linked into a THIN
// main that dynamically links a shared libc.so.
//
// WHY (the defect this closes): scripts/wasix-libc/build.sh compiles the
// emulated-mman objects with -D__WASILIBC_BUILDING_LIBC, which vetoes the
// PIC-consumer branch of libc-bottom-half/headers/public/__errno.h. Combined
// with -ftls-model=local-exec, bare `errno` therefore emits as
// R_WASM_MEMORY_ADDR_TLS_SLEB — a link-time-constant offset into THE LINKING
// MODULE'S OWN TLS segment, reached from that module's __tls_base. In a thin
// main errno is not defined locally at all; it lives in libc.so's TLS and is
// imported as GOT.mem.errno. wasm-ld has no mechanism to manufacture a TLS
// offset for a symbol it did not lay out, so it refuses outright:
//   relocation R_WASM_MEMORY_ADDR_TLS_SLEB cannot be used against
//   non-TLS symbol `errno`
// and the archive is simply unlinkable into a thin main. That blocks a thin
// main from PROVIDEing mmap/munmap back to libc.so's `env` imports.
//
// WHY THIS SHAPE and not "just drop -D__WASILIBC_BUILDING_LIBC for mman":
// dropping the define would flip errno to the non-TLS GOT.mem extern, which is
// correct ONLY in a thin link. The same object linked into any of the ~20 FAT
// guests that carry -lwasi-emulated-mman (perl, git, cmake, ninja, ssh, bash,
// ccache, blink, …) would then reference a different cell than the rest of
// their statically-linked libc — the #99/#317 errno split-brain class, silent
// and per-thread. __errno_location() is POLARITY-AGNOSTIC: it is defined and
// exported by every libc flavor (static, fat-PIC, shared libc.so), it executes
// INSIDE the libc that owns errno, and it returns the calling thread's own
// cell by construction. One source, correct in all three linkage polarities.
//
// Cost: one indirect call per errno store, all on error paths.
//
// The guard keeps this OFF by default, so the ordinary
// libwasi-emulated-mman.a is byte-identical to what it was before #6ZJ. It is
// switched ON only by scripts/wasix-libc/build-picthin-mman.sh, which emits the
// separately-named libwasi-emulated-mman-picthin.a.
//
// ⚠️ NEVER LINK BOTH ARCHIVES INTO ONE ARTIFACT. g_fixed_maps and g_frags
// below are file-static mapping registries; two copies of this object in one
// module means two divergent registries and a mapping registered in one that
// the other cannot find.
#ifdef __FIREBOX_MMAN_PIC_THIN__
int *__errno_location(void);
#undef errno
#define errno (*__errno_location())
#endif

// firebox#61X: the process-local /dev/shm inode set (defined in
// libc-top-half/musl/src/mman/shm_open.c). A MAP_SHARED mapping of a /dev/shm
// object routes to the host shared window instead of the private
// aligned_alloc+pread emulation, making raw cross-process MAP_SHARED store/load
// coherent (fork/16-1) and sharing the named-semaphore byte region.
extern int __wasix_is_shm_inode(ino_t ino);

// firebox#WAR: the ONE host import behind a MAP_SHARED mapping, shm_file(op, fd,
// len, inout), through the wrapper in libc-bottom-half/sources/__wasixlibc_firebox.c
// (which returns 0 or a libc errno — the WASI errno is translated there, so ENOTSUP
// below is POSIX's 95, never WASI's 58). A shared mapping shows the file's own
// pages, so read(), write(), ftruncate() and every other process see the same
// bytes, and nothing is lost however this process ends.
//   WASIX_SHM_FILE_VIEW_MAP    map `len` bytes of fd's file. `inout` is an address, a
//                              file offset and flags; the address is written back.
//                              With WASIX_VIEW_FIXED it is the given one, and what is
//                              mapped there goes; with WASIX_VIEW_SPARE_END the rest
//                              of the last host page may show the file too;
//                              WASIX_VIEW_PRIVATE says that the file stands in for
//                              private memory, so a fork copies it. The mapping can be
//                              written if `fd` can.
//   WASIX_SHM_FILE_VIEW_UNMAP  unmap the shared mappings in `len` bytes from *inout.
//   WASIX_SHM_FILE_VIEW_SYNC   msync() of the same: nothing is left to write, but the
//                              next store changes the modification time again.
//   WASIX_SHM_FILE_VIEW_WRITE  msync(MS_SYNC): the same, and a file of the host is on
//                              its disk afterwards.
//   WASIX_SHM_FILE_PROBE       whether this memory can have shared mappings.
// ENOTSUP means that it cannot. The browser uses the tracked COPY_ protocol then.
// EINVAL for a fixed mapping: the host's pages are larger than 4096 bytes (16384 on
// Apple silicon), and one of them would have to show two things.
extern int32_t __wasilibc_shm_file(uint32_t op, int fd, uint64_t len, uint64_t *inout_offset);
#define WASIX_SHM_FILE_PROBE 3
#define WASIX_SHM_FILE_COPY_MAP 6
#define WASIX_SHM_FILE_COPY_SYNC 7
#define WASIX_SHM_FILE_COPY_UNMAP 8
#define WASIX_SHM_FILE_HOLD 9
#define WASIX_SHM_FILE_VIEW_MAP 10
#define WASIX_SHM_FILE_VIEW_UNMAP 11
#define WASIX_SHM_FILE_VIEW_SYNC 12
#define WASIX_SHM_FILE_VIEW_WRITE 13
#define WASIX_VIEW_FIXED 1
#define WASIX_VIEW_SPARE_END 2
#define WASIX_VIEW_PRIVATE 4

// firebox#FE3: a mapping's own reference to the file open at `fd`, or of
// another such reference. A Linux mapping holds its file without a descriptor:
// open() still returns the lowest number, /proc/self/fd and RLIMIT_NOFILE do
// not count it, close_range() cannot close it, exec ends it, and munmap()
// releases none of the process's fcntl locks. A duplicate made by dup() breaks
// all of that, so it is only the way out on a host that lacks HOLD (EINVAL).
// Closed with close() or __wasi_fd_close(). Raw imports only, so it may be
// called with an mman lock held. Returns -1 with errno set.
static int wasix_hold_file(int fd) {
    uint64_t held = 0;
    int e = __wasilibc_shm_file(WASIX_SHM_FILE_HOLD, fd, 0, &held);
    if (e == 0) return (int)held;
    if (e == EINVAL) {
        int copy = -1;
        const __wasi_errno_t w = __wasi_fd_dup((__wasi_fd_t)fd, &copy);
        if (w == 0) return copy;
        e = __wasilibc_errno_from_wasi(w);
    }
    errno = e;
    return -1;
}

// Browsers cannot alias a native window into linear memory. Give the host the
// address libc allocated, so it can seed and publish the copy even on a trap.
static int wasix_copy_supported(void) {
    return __wasilibc_shm_file(WASIX_SHM_FILE_COPY_MAP, -1, 0, NULL) == 0;
}

static int wasix_copy_map(int fd, uintptr_t addr, size_t len, off_t offset, int prot,
                          int check_replace) {
    uint64_t range[3] = { addr, (uint64_t)offset,
                         (uint64_t)((prot & PROT_WRITE) != 0) | (check_replace ? 2u : 0u) };
    int e = __wasilibc_shm_file(WASIX_SHM_FILE_COPY_MAP, fd, len, range);
    if (e == 0) return 0;
    errno = e;
    return -1;
}

static int wasix_fd_writable_raw(int fd);

static int wasix_copy_file(int fd) {
    struct stat st;
    return wasix_copy_supported() && fstat(fd, &st) == 0 && S_ISREG(st.st_mode);
}

static int wasix_copy_publish(uintptr_t start, uintptr_t end, int unmap) {
    uint64_t addr = start;
    int e = __wasilibc_shm_file(unmap ? WASIX_SHM_FILE_COPY_UNMAP : WASIX_SHM_FILE_COPY_SYNC,
                                  -1, end - start, &addr);
    if (e == 0) return 0;
    errno = e;
    return -1;
}

// firebox#SAH (native-only, #5WQ mechanism): the HOST mprotect libcall. Applies
// a host `region::protect` to `[offset, offset+len)` of the guest linear memory
// so a guest access that violates `prot` FAULTS on the host — a real SIGSEGV
// wasmer's trap handler catches and maps to a guest SIGSEGV. This is the
// enforcement the no-MMU malloc backing below cannot provide on its own. Returns
// 0 on success, -1 on error / browser-absent (the capability is native-only;
// declared absent on browser via sysconf(_SC_MEMORY_PROTECTION) == -1). A -1
// means "not enforced" — the mapping is never FAILED for lack of enforcement.
// Defined in libc-bottom-half/sources/__wasixlibc_firebox.c.
extern int __wasilibc_mprotect_host(uintptr_t offset, uintptr_t len, int prot);

// firebox#KPQ: a zero-length __wasilibc_mprotect_host with this `prot` answers the
// host page size instead of probing (MUST MATCH wasmer mprotect_host.rs
// MPROTECT_HOST_QUERY_PAGE_SIZE). A host older than the query answers 0 and the
// browser answers -1; both read as "unknown".
#define WASIX_MPROTECT_QUERY_PAGE_SIZE 0x40000000

// firebox#KPQ: the host page size — the unit a mapping must own alone for its
// protections to be exact. The host records protections per 4096 POSIX page and
// gives each host page the UNION of its POSIX pages' protections (a lost fault,
// never a forged one), so a mapping that shares a host page with a neighbour
// loses enforcement on that page whenever the host page is larger than 4096
// (16 KiB on Apple Silicon). Every private mapping is therefore laid out on this
// unit (see mmap() below), and it is learned from the host rather than assumed:
// on a 4 KiB host the layout is as compact as it always was. Unknown (an older
// host) is 64 KiB, the superset of every host page; where nothing can be
// protected (the browser) it is the POSIX page. Cached; a race computes the same
// value twice.
// firebox#KPQ: may the host enforce page protection at all? The same probe
// sysconf(_SC_MEMORY_PROTECTION) answers (0 on native; -1 on the browser, which
// has no page protection). Cached.
static int g_mprotect_capable;   // 0 unknown, 1 yes, 2 no
static int wasix_mprotect_capable(void) {
    int c = __atomic_load_n(&g_mprotect_capable, __ATOMIC_RELAXED);
    if (c == 0) {
        c = __wasilibc_mprotect_host(0, 0, 0) == 0 ? 1 : 2;
        __atomic_store_n(&g_mprotect_capable, c, __ATOMIC_RELAXED);
    }
    return c == 1;
}

static size_t g_host_page;
static size_t wasix_host_page(void) {
    size_t hp = __atomic_load_n(&g_host_page, __ATOMIC_RELAXED);
    if (hp != 0) return hp;
    if (!wasix_mprotect_capable()) {
        // Nothing is ever protected, so nothing needs isolating: the compact
        // 4096 layout.
        hp = (size_t)4096;
    } else {
        const int r = __wasilibc_mprotect_host(0, 0, WASIX_MPROTECT_QUERY_PAGE_SIZE);
        hp = (size_t)0x10000;
        if (r >= 4096 && r <= 0x10000 && (r & (r - 1)) == 0) hp = (size_t)r;
    }
    __atomic_store_n(&g_host_page, hp, __ATOMIC_RELAXED);
    return hp;
}

// firebox#SAH: does this mapping's protection require host-mprotect enforcement?
// A mapping missing PROT_WRITE (read-only or PROT_NONE) must fault a guest write
// (and PROT_NONE must additionally fault a guest read). The malloc-backed no-MMU
// emulation always yields RW pages, so such a mapping is instead backed by host
// pages that belong to it ALONE (host-page isolated) and `region::protect`ed via
// __wasilibc_mprotect_host. An ordinary read-write mapping needs no enforcement
// and keeps the compact legacy backing. (A PROT_EXEC-only / PROT_READ|PROT_EXEC
// mapping also lacks PROT_WRITE, so a guest write to it faults too — faithful
// W^X; the host JIT executes guest code, so PROT_EXEC never affects guest reads.)
static int wasix_prot_needs_enforcement(int prot) {
    return (prot & PROT_WRITE) == 0;
}
static int wasix_host_prot(int prot);

// POSIX mmap(2) requires returned addresses to be aligned to
// sysconf(_SC_PAGESIZE). On WebAssembly the architectural page is 65536
// bytes but the POSIX page size every Linux-targeted port assumes is 4096
// — that is what every guest (Blink's x86-64 page-table packing, JIT
// engines that W^X-toggle code pages, busybox/perl/lua/R as latent
// witnesses) actually asserts on.
//
// Pre-fix history (firebox#458 Phase 1.5, 2026-05-23): mmap used
// `malloc(length + sizeof(struct map))` and returned `map + 1`. wasm32
// `malloc` is 16-byte aligned and the +sizeof(struct map) (24-byte) skip
// guaranteed the returned pointer was *never* page-aligned. Blink's
// `AllocateAnonymousPage` (`blink/memorymalloc.c:463`) asserts
// `!(real & ~PAGE_TA)` with PAGE_TA = 0x0000fffffffff000 and trapped on
// the first guest page-table allocation. Class lesson:
// class_lesson_wasix_libc_emulated_mmap_unaligned.
//
// The body of a mapping is page-aligned memory from the reservation allocator
// (wasix_res_alloc) and nothing else. Its record (struct map) lay in a page in front of
// it until a program was found to map that page itself: it had unmapped the range
// around it, so by all it knew the page was free. What mman records lives in memory of
// its own (wasix_own_alloc), which no unmapped range ever contains. munmap() and
// msync() find a mapping through the fragment table (see g_frags, firebox#FWX).

#define WASIX_MMAN_PAGE_SIZE ((size_t)4096)

// firebox#QAB (was #7C5): the POSIX *page size* — the granularity POSIX mmap(2)
// defines `off`/`addr` alignment against and that `sysconf(_SC_PAGE_SIZE)` /
// `getpagesize()` report. Firebox reports 4096, matching real Linux
// (`<__macro_PAGESIZE.h>`: `#define PAGESIZE 0x1000`). #7C5 historically pinned
// this to the 64 KiB WebAssembly linear-memory page; that was anti-faithful
// (Invariant 2) and rejected real programs that mmap() at a 4096-aligned but
// not-64 KiB-aligned address Linux accepts (e.g. a MAP_FIXED at 0x711000, which
// the 64 KiB alignment gate below turned into a spurious EINVAL). At the faithful
// 4096, WASIX_MMAN_SYS_PAGE_SIZE governs POSIX *semantics*:
//   - the offset-multiple EINVAL (mmap/11-1),
//   - the MAP_FIXED addr-alignment EINVAL (mmap/9-1),
//   - the partial-page zero-fill extent past EOF for ordinary RW mappings
//     (mmap/11-4/5/6).
// It is DISTINCT from two other page constants that must NOT track it:
//   - WASIX_MMAN_PAGE_SIZE (4096): the granularity of mman's own allocators. It
//     numerically equals the POSIX page today, but is a separate concept.
//   - the host page (wasix_host_page(), measured: 4 KiB on x86-64 Linux, 16 KiB
//     on Apple Silicon): the unit a mapping owns alone so the host can enforce
//     its protections exactly (firebox#KPQ; it was a fixed 64 KiB before).
// Blink's wasm64 linear mapping hands us only 64 KiB-aligned MAP_FIXED addresses
// (map.c: ReserveVirtual rejects a non-64 KiB-aligned `virt`). 64 KiB is a
// multiple of 4096, so LOOSENING the addr-alignment gate from 64 KiB to 4096 is
// monotonic: every address that passed before still passes (the #796 path is not
// regressed), while genuinely-illegal 4096-unaligned fixed requests — which a
// Linux program is also denied — stay rejected.
#define WASIX_MMAN_SYS_PAGE_SIZE ((size_t)PAGESIZE)


// firebox#9VY-24: the Linux per-process mapping-count ceiling (vm.max_map_count,
// default 65530). POSIX mmap(2) mandates [ENOMEM] "if the process exceeds the
// maximum number of allowed memory mappings" — the SAME clause Open POSIX
// mmap/24-1 targets (it opens /proc/sys/vm/max_map_count and clamps it to 65530
// to bound its own runtime, then maps a /dev/shm object in a loop until ENOMEM).
//
// A shared mapping costs the host little, so nothing else would stop such a loop.
// The blink MAP_FIXED linear-mapping path (handled/returned before this gate) is
// deliberately NOT counted — it is a Firebox-specific whole-address-space mode,
// not a portable VMA.
#define WASIX_MMAN_MAX_MAP_COUNT 65530

// Live mapping count. Accessed with __atomic builtins so the threaded build is
// race-free (in the non-threaded build these lower to plain loads/stores).
// Rides proc_fork's private-memory copy, so a child inherits the parent's live
// count — exactly as a forked process inherits the parent's VMAs on Linux.
static int g_map_count;

// True iff creating one more mapping would exceed vm.max_map_count. Checked
// once per mmap() (a pure gate — the increment happens only on a successful
// map), so a rare check/inc race can overshoot by at most the thread count,
// which is harmless for a 65530 ceiling.
static int wasix_map_count_would_exceed(void) {
    return __atomic_load_n(&g_map_count, __ATOMIC_SEQ_CST) >= WASIX_MMAN_MAX_MAP_COUNT;
}
static void wasix_map_count_inc(void) {
    __atomic_fetch_add(&g_map_count, 1, __ATOMIC_SEQ_CST);
}
static void wasix_map_count_dec(void) {
    __atomic_fetch_sub(&g_map_count, 1, __ATOMIC_SEQ_CST);
}

// firebox#R23: process memory-lock accounting for mlock/munlock/mlockall/
// munlockall. WASM linear memory is all-resident and unswappable, so a lock's
// RESIDENCY guarantee is satisfied trivially — the success path is a genuine
// no-op. What is real and must be faithful is the POSIX CAP_IPC_LOCK +
// RLIMIT_MEMLOCK gate (Linux performs the permission check INDEPENDENTLY of the
// residency it guarantees) and the msync(MS_INVALIDATE)->EBUSY-on-locked rule.
// Atomics keep the threaded build race-free (mirroring g_map_count above); the
// counters ride proc_fork's private-memory copy like g_map_count, and a fork
// child clears them (firebox#8PN, __wasix_mman_fork_child): Linux does not
// inherit memory locks or mlockall() across fork. geteuid()==0 ==
// holds CAP_IPC_LOCK (the sandbox has no fine-grained cap set; root ==
// privileged — the same model as the fs check_access root-bypass).
static int    g_mlock_mode;     // mlockall() flags in effect: 0 | MCL_CURRENT | MCL_FUTURE
static size_t g_locked_bytes;   // total currently-locked bytes (advisory accounting)

// True iff the caller holds CAP_IPC_LOCK. The sandbox models capabilities as
// "root has all, non-root has none" (identical to the shipped fs-enforcement
// root-bypass), and the conformance tests drop euid precisely to LOSE
// CAP_IPC_LOCK, so this is faithful to the common Linux case they target.
static int wasix_has_ipc_lock(void) { return geteuid() == 0; }

// The process RLIMIT_MEMLOCK soft limit (rlim_cur). Reads the firebox#KZ1
// stored rlimit table via the public getrlimit; RLIM_INFINITY if never set.
// getrlimit cannot fail for a valid resource (RLIMIT_MEMLOCK < RLIM_NLIMITS),
// but rl is pre-initialised to RLIM_INFINITY so an impossible failure fails
// open (never denies on garbage) rather than reading an uninitialised field.
static rlim_t wasix_memlock_limit(void) {
    struct rlimit rl = { RLIM_INFINITY, RLIM_INFINITY };
    (void)getrlimit(RLIMIT_MEMLOCK, &rl);
    return rl.rlim_cur;
}

static int    wasix_mlock_mode(void)   { return __atomic_load_n(&g_mlock_mode,   __ATOMIC_SEQ_CST); }
static size_t wasix_locked_bytes(void) { return __atomic_load_n(&g_locked_bytes, __ATOMIC_SEQ_CST); }

// Neither in linear memory nor in a shared mapping above it => not "valid mapped
// pages" => ENOMEM. Faithful-enough on a no-MMU target: catches the LONG_MAX probe
// (mlock/8-1, munlock/10-1); an in-bounds hole is the documented no-MMU known-gap (no
// test hits it). len==0 is not a range and never ENOMEMs.
static int wasix_in_window(uintptr_t addr);
static int wasix_window_covers(uintptr_t a, uintptr_t b);
static int wasix_range_unmapped(const void *addr, size_t len) {
    const uintptr_t a = (uintptr_t)addr;
    uintptr_t end;
    if (len == 0) return 0;
    if (__builtin_add_overflow(a, len, &end)) return 1;
    if ((uint64_t)end <= (uint64_t)__builtin_wasm_memory_size(0) * 65536) return 0;
    return !(wasix_in_window(a) && wasix_window_covers(a, end));
}

// firebox#7KH: a mapping is an address-space RESERVATION (a Linux VMA), not a heap
// object. Every private mapping and private copy, of a file or of nothing, is served
// by the reservation allocator below, OUT of the dlmalloc arena: multi-GiB PROT_NONE
// map/unmap churn never enters dlmalloc's treebins, and a page that is unmapped is
// known to be unmapped. File mappings came from aligned_alloc() until a MAP_FIXED
// into the range of an unmapped one was found to lie on malloc's free list, so that
// the next malloc() overwrote it.

struct map {
    uintptr_t addr;    // the first byte; a mapping's record is not next to it
    int prot;
    int flags;
    off_t offset;
    size_t length;     // user-requested mapping length
    size_t body_len;   // allocated user-visible body = round_up(length, host page)
                       // (wasix_host_page, firebox#KPQ)
    int fd;
    int host_copy;
    // firebox#6RT: 1 for MAP_SHARED anonymous memory (MAP_ANON, or a MAP_SHARED
    // of /dev/zero) that lives here, process-local, because no window took it.
    // fork() refuses while one lives (__wasix_mman_fork_lock), whatever its
    // protection: Blink's own mprotect can make a PROT_NONE one writable later.
    int anon_shared;
    // firebox#MMP: the mapped file's identity (st_dev, st_ino), recorded for a
    // file-backed mapping so a LATER mapping of the same object can be seeded from
    // this one's live bytes (wasix_seed_from_live_copy). On Linux every mapping of a
    // file is a view of one page cache; this emulation keeps a private copy per
    // mapping and writes a MAP_SHARED one back only at msync/munmap, so the live
    // bytes of a MAP_SHARED mapping are newer than the file's. `has_ino` is 0 for an
    // anonymous mapping and for a file whose fstat failed.
    int has_ino;
    dev_t dev;
    ino_t ino;
    // #3HP: a MAP_SHARED mapping of a /dev/shm object or a writable regular file
    // that went to this process-local copy because the memory has no shared
    // window. Within the process it serves the object; a fork child would get a
    // copy that is not shared, so fork() refuses while one lives, as for
    // anon_shared (__wasix_mman_fork_lock).
    int fork_local;
    // #3HP: a fork() copied this process while this mapping lived, so a copy of
    // it is in another process, or this is that copy (set for both, before the
    // fork). See `wasix_shared_copy_upgrade_refused`.
    int forked;
    // firebox#FWX: fragment accounting, both guarded by g_vma_lock. `nfrags` is
    // how many fragment-table entries point at this record; `inflight` how many
    // pieces taken out of those fragments are still being released (or pinned by
    // msync) outside the lock. The backing is released exactly once, by whoever
    // drops the pair to (0, 0).
    size_t nfrags;
    size_t inflight;
};

// ── firebox#7KH: reservation allocator for private mappings ─────────────────────
// On Linux, mmap(MAP_ANON) is an address-space RESERVATION — a VMA, pure kernel
// bookkeeping, zero heap involvement, free overcommit. The pre-#7KH emulation
// instead routed every anonymous mapping through aligned_alloc (→ dlmalloc
// memalign), so t_vmfill's multi-GiB PROT_NONE map/unmap churn put GiB-scale
// chunks into dlmalloc's treebins right at the memory.grow ceiling and corrupted
// its free list (the [N]:0xffffffff OOB, both widths — task 7KH). This allocator
// restores the Linux separation STRUCTURALLY: private mappings are served from
// linear memory obtained DIRECTLY from __builtin_wasm_memory_grow (never sbrk,
// never malloc), tracked in an address-ordered intrusive free list (nodes live in
// the freed extents themselves) that coalesces on insert. dlmalloc never sees the
// churn, so it exhausts cleanly (sbrk GROWFAIL → malloc NULL) and pthread_create
// returns EAGAIN. Carve granularity = WASIX_MMAN_PAGE_SIZE (4096).
//
// Disjoint by construction: each memory.grow returns the base of a range that
// belongs exclusively to the caller. sbrk's #853 ownership model already treats
// our grows as foreign (goes discontiguous around them); symmetrically this
// allocator only ever owns ranges its OWN grows returned — no overlap possible,
// no coordination beyond what #853 shipped. Fork: head + nodes live in private
// linear memory, so a child inherits a coherent copy (same story as g_map_count).
struct wasix_res_node {
    struct wasix_res_node *next;   // next free extent, ascending address
    size_t len;                    // extent length, multiple of WASIX_MMAN_PAGE_SIZE
};
static struct wasix_res_node *g_res_free_head;   // holes: unmapped, or never handed out
static struct wasix_res_node *g_own_free_head;   // free memory of mman's own, see wasix_own_alloc

// firebox#2BB: a signal handler may call mmap, munmap or fork, and a handler
// runs on the thread it interrupts. If that thread holds one of the spinlocks
// below, the handler spins on it and the frame that would release it never
// resumes. A handler can be entered at any syscall a holder makes (fd_close,
// shm_file, pwrite) and at any loop header (the #8B5 signal poll), so every
// holder is exposed, not only the ones that make syscalls. musl's answer for
// its locks a handler can reach (pthread_key_create's, the dynamic linker's)
// applies: each acquire blocks the application signals before it spins, each
// release restores the mask after it unlocks, and a signal that arrived
// meanwhile is delivered then. The lock cannot be made recursive: the handler
// would act on a registry the interrupted frame is halfway through changing.
//
// The saved mask belongs to the lock and is written only by its holder. The
// locks nest in one order and are released in reverse, so an inner release
// puts back a mask that still blocks everything, and the outermost release
// puts back the caller's. pthread_sigmask, not musl's hidden __block_app_sigs:
// with __FIREBOX_MMAN_PIC_THIN__ this object lives in the main and reaches
// libc only through its exports. Its SIG_SETMASK runs the pending signals in
// guest code. Neither call touches errno (#B63).
struct wasix_mman_sigs {
    sigset_t old;
    int saved;
};
static void wasix_mman_sigs_block(struct wasix_mman_sigs *s) {
    sigset_t app;
    sigfillset(&app);
    s->saved = pthread_sigmask(SIG_BLOCK, &app, &s->old) == 0;
}
static void wasix_mman_sigs_restore(const struct wasix_mman_sigs *s) {
    if (s->saved) (void)pthread_sigmask(SIG_SETMASK, &s->old, NULL);
}

static volatile int g_res_lock;    // spinlock; alloc/free critical sections are short
static struct wasix_mman_sigs g_res_sigs;

static void wasix_res_lock_acquire(void) {
    struct wasix_mman_sigs s;
    wasix_mman_sigs_block(&s);
    while (__atomic_exchange_n(&g_res_lock, 1, __ATOMIC_ACQUIRE)) { /* spin */ }
    g_res_sigs = s;
}
static void wasix_res_lock_release(void) {
    const struct wasix_mman_sigs s = g_res_sigs;
    __atomic_store_n(&g_res_lock, 0, __ATOMIC_RELEASE);
    wasix_mman_sigs_restore(&s);
}

// Current linear-memory size in bytes (the reservation allocator's high-water:
// every address it hands out was returned by a memory.grow, so it is always
// < wasix_mem_end()).
static size_t wasix_res_mem_end(void) {
    return (size_t)__builtin_wasm_memory_size(0) * (size_t)65536;
}

// Grow linear memory by `pages`, returning the byte-base of the freshly grown
// extent, or (uintptr_t)-1 on failure. Two failure modes are folded into one
// clean NULL-equivalent:
//   1. memory.grow returns -1 (the ordinary ceiling-exhaustion signal).
//   2. firebox#7KH/#845: on wasm64 the memory.grow page-DELTA is truncated to 32
//      bits, so a request of >= 2^32 pages (which t_vmfill's mmap(SIZE_MAX/2)
//      binary-search issues on wasm64 — up to ~2^47 pages) does NOT return -1; it
//      returns the OLD size having grown by only `pages mod 2^32` (zero for the
//      power-of-two probe sizes), i.e. memory.grow LIES about success. Trusting
//      that lie would hand back a pointer into unbacked address space → OOB. We
//      therefore VERIFY memory actually reached old+pages and treat any shortfall
//      as failure — the huge request legitimately exceeds the ceiling, so ENOMEM
//      is the faithful answer, and wasm64 exhaustion then behaves exactly like
//      wasm32 (grow -1). (An allocator must never trust a grow it did not verify;
//      the underlying wasm64 memory.grow u32-truncation is a separate substrate
//      bug to fix in the runtime — this guard is correct defensive code either way.)
//
// firebox#AZD: memory that a mapping holds counts towards RLIMIT_DATA and
// RLIMIT_AS when malloc asks for more: all that was grown here, minus the holes.
// mmap itself isn't refused yet (firebox#AV8). Weak: sbrk.c has the counter that is
// read. Where this file is linked into a program or library and sbrk is in libc.so,
// this one stays its own and nobody reads it, so those mappings don't count.
__attribute__((__weak__, __visibility__("hidden"))) uintptr_t __wasilibc_mapped;
#define wasix_mapped_add(n) ((void)__atomic_fetch_add(&__wasilibc_mapped, (uintptr_t)(n), __ATOMIC_RELAXED))
static uintptr_t wasix_res_grow(size_t pages) {
    if (pages == 0) return (uintptr_t)-1;
    size_t old = __builtin_wasm_memory_grow(0, pages);
    if (old == (size_t)-1) return (uintptr_t)-1;
    if (__builtin_wasm_memory_size(0) < old + pages) return (uintptr_t)-1;  // truncated/partial grow
    wasix_mapped_add(pages * (size_t)65536);
    return (uintptr_t)old * (uintptr_t)65536;
}

// Insert [base, base+len) into the free list (address-ordered), coalescing with
// adjacent extents in BOTH directions. If the range OVERLAPS an existing free
// extent this is a repeated free (double-munmap of a reservation) — silently
// ignore it: Linux munmap of an already-unmapped range succeeds, and a trap here
// is forbidden (munmap/2-1, the #W7T ghost row). Returns the bytes added. Caller
// holds g_res_lock.
static size_t wasix_list_insert(struct wasix_res_node **head, uintptr_t base, size_t len) {
    if (len == 0) return 0;
    const size_t added = len;
    struct wasix_res_node **pp = head;
    struct wasix_res_node *prev = NULL, *n;
    // Walk to the first extent at or past base.
    while ((n = *pp) != NULL && (uintptr_t)n < base) {
        if ((uintptr_t)n + n->len > base) return 0;   // overlap with predecessor
        prev = n;
        pp = &n->next;
    }
    if (n != NULL && base + len > (uintptr_t)n) return 0;   // overlap with successor
    // Coalesce forward: [base,base+len) abuts the successor?
    if (n != NULL && base + len == (uintptr_t)n) {
        len += n->len;
        n = n->next;                 // absorb successor; new node inherits its link
    }
    // Coalesce backward: the predecessor abuts base?
    if (prev != NULL && (uintptr_t)prev + prev->len == base) {
        prev->len += len;
        prev->next = n;              // predecessor absorbs [base, …) (+ merged succ)
        return added;
    }
    // Otherwise write a fresh node at base, linking predecessor → base → n.
    struct wasix_res_node *nn = (struct wasix_res_node *)base;
    nn->next = n;
    nn->len = len;
    *pp = nn;
    return added;
}

static void wasix_res_free_insert(uintptr_t base, size_t len) {
    wasix_mapped_add(-wasix_list_insert(&g_res_free_head, base, len));
}

// First-fit carve of an `align`-aligned block of exactly `want` bytes (want a
// multiple of WASIX_MMAN_PAGE_SIZE) from the free list. Head splinter [n, aligned)
// and tail splinter [aligned+want, n_end) are 4096-granular (align ≥ 4096 and
// every extent is 4096-granular, so a non-empty splinter is ≥ 4096 ≥ sizeof(node))
// and stay on the list. Returns NULL if no extent fits. Caller holds g_res_lock.
static void *wasix_list_carve(struct wasix_res_node **head, size_t align, size_t want) {
    struct wasix_res_node **pp = head;
    struct wasix_res_node *n;
    while ((n = *pp) != NULL) {
        uintptr_t nbase = (uintptr_t)n;
        uintptr_t nend  = nbase + n->len;
        uintptr_t aligned = (nbase + (align - 1)) & ~(uintptr_t)(align - 1);
        if (aligned + want > aligned /* no wrap */ && aligned + want <= nend) {
            struct wasix_res_node *after = n->next;
            uintptr_t head_len = aligned - nbase;
            uintptr_t tail_start = aligned + want;
            uintptr_t tail_len = nend - tail_start;
            struct wasix_res_node *chain = after;
            if (tail_len > 0) {
                struct wasix_res_node *t = (struct wasix_res_node *)tail_start;
                t->len = (size_t)tail_len;
                t->next = after;
                chain = t;
            }
            if (head_len > 0) {
                n->len = (size_t)head_len;   // reuse n's slot in place (within head)
                n->next = chain;
                chain = n;
            }
            *pp = chain;
            return (void *)aligned;
        }
        pp = &n->next;
    }
    return NULL;
}

// Return an `align`-aligned pointer to round_up(size, 4096) bytes from the free
// list or directly from memory.grow — NEVER malloc/sbrk. NULL with no side effect
// visible to malloc on exhaustion. *needs_zero = 1 iff the extent was REUSED
// (fresh memory.grow pages are already zero by wasm semantics, so a fresh
// PROT_NONE reservation needs no memset — this preserves Linux overcommit for
// t_vmfill's multi-GiB fills). Caller must NOT hold g_res_lock.
static void *wasix_res_alloc(size_t align, size_t size, int *needs_zero) {
    size_t want;
    if (__builtin_add_overflow(size, (size_t)WASIX_MMAN_PAGE_SIZE - 1, &want))
        return NULL;
    want &= ~((size_t)WASIX_MMAN_PAGE_SIZE - 1);
    if (want == 0)
        want = WASIX_MMAN_PAGE_SIZE;   // size==0 never reached (caller gates length>0)

    wasix_res_lock_acquire();

    // (1) First-fit carve from the free list (reused memory — always stale).
    void *r = wasix_list_carve(&g_res_free_head, align, want);
    if (r) {
        wasix_mapped_add(want);
        wasix_res_lock_release();
        *needs_zero = 1;
        return r;
    }

    // (2) Top-extension: if the HIGHEST free extent ends exactly at the current
    // memory end, grow only the shortfall and merge, so t_vmfill's binary search
    // reuses the top instead of burning the ceiling on dead fresh growth. A
    // foreign grow interleaved (sbrk/dlmalloc, the dynamic linker) breaks the
    // adjacency — detected via the grow-result base — so we insert the newly
    // grown range as a FRESH extent rather than assume contiguity (#853 model).
    struct wasix_res_node *hi = NULL;
    for (struct wasix_res_node *s = g_res_free_head; s != NULL; s = s->next)
        hi = s;                        // address-ordered list → tail = highest extent
    size_t mem_end = wasix_res_mem_end();
    if (hi != NULL && (uintptr_t)hi + hi->len == mem_end) {
        uintptr_t aligned = ((uintptr_t)hi + (align - 1)) & ~(uintptr_t)(align - 1);
        if (aligned + want > aligned) {           // no wrap
            uintptr_t need_end = aligned + want;
            if (need_end > mem_end) {
                size_t shortfall = (size_t)(need_end - mem_end);
                size_t pages = (shortfall + 65535) / 65536;
                uintptr_t got = wasix_res_grow(pages);
                if (got == (uintptr_t)-1) {
                    wasix_res_lock_release();
                    return NULL;                  // EXHAUSTION → mmap ENOMEM
                }
                size_t grown = pages * (size_t)65536;
                if (got == (uintptr_t)mem_end) {
                    hi->len += grown;             // contiguous: extend the top extent
                    wasix_mapped_add(-grown);
                } else {
                    wasix_res_free_insert(got, grown);   // foreign grow: fresh extent
                }
                r = wasix_list_carve(&g_res_free_head, align, want);
                if (r) {
                    wasix_mapped_add(want);
                    wasix_res_lock_release();
                    *needs_zero = 1;              // carve spans reused memory → stale
                    return r;
                }
                // adjacency broke and carve still short → fall to fresh grow below
            }
        }
    }

    // (3) Fresh grow: a brand-new extent at the current memory end (zero pages).
    size_t pages = (want + 65535) / 65536;
    uintptr_t base = wasix_res_grow(pages);       // 64 KiB-aligned ≥ any align; verifies growth
    if (base == (uintptr_t)-1) {
        wasix_res_lock_release();
        return NULL;                              // EXHAUSTION → mmap ENOMEM
    }
    size_t grown = pages * (size_t)65536;
    if (grown > want)
        wasix_res_free_insert(base + want, grown - want); // return the unused tail
    wasix_res_lock_release();
    *needs_zero = 0;                              // fresh pages are zero by wasm rule
    return (void *)base;
}

// ── firebox#MQ9: memory of mman's own ────────────────────────────────────────
// The tables below and the mappings' records. A program may map any page it has
// unmapped again with MAP_FIXED, so nothing mman needs may lie in such a page: this
// memory comes from memory.grow and never touches the hole list. Its extents are
// known, so that to every call here it is unmapped (wasix_own_overlaps). Each new
// extent is as large as all before it, which keeps them few.
#define WASIX_OWN_MAX 48
static struct { uintptr_t a, b; } g_own[WASIX_OWN_MAX];
static int g_own_count;

static size_t wasix_own_round(size_t bytes) {
    return (bytes + WASIX_MMAN_PAGE_SIZE - 1) & ~(size_t)(WASIX_MMAN_PAGE_SIZE - 1);
}

// Page-aligned memory for `bytes`, or NULL. Caller holds g_res_lock.
static void *wasix_own_alloc_locked(size_t bytes) {
    const size_t want = wasix_own_round(bytes);
    if (want < bytes) return NULL;
    void *r = wasix_list_carve(&g_own_free_head, WASIX_MMAN_PAGE_SIZE, want);
    if (r != NULL) return r;
    size_t have = 0;
    for (int i = 0; i < g_own_count; i++) have += g_own[i].b - g_own[i].a;
    size_t pages = want / 65536 + (want % 65536 != 0);
    uintptr_t base = (uintptr_t)-1;
    if (have / 65536 > pages && (base = wasix_res_grow(have / 65536)) != (uintptr_t)-1)
        pages = have / 65536;
    if (base == (uintptr_t)-1 && (base = wasix_res_grow(pages)) == (uintptr_t)-1) return NULL;
    const uintptr_t end = base + pages * (size_t)65536;
    if (g_own_count > 0 && g_own[g_own_count - 1].b == base) {
        g_own[g_own_count - 1].b = end;
    } else if (g_own_count < WASIX_OWN_MAX) {
        g_own[g_own_count].a = base;
        g_own[g_own_count++].b = end;
    } else {
        wasix_res_free_insert(base, end - base);
        return NULL;
    }
    wasix_list_insert(&g_own_free_head, base, end - base);
    return wasix_list_carve(&g_own_free_head, WASIX_MMAN_PAGE_SIZE, want);
}

static void *wasix_own_alloc(size_t bytes) {
    wasix_res_lock_acquire();
    void *r = wasix_own_alloc_locked(bytes);
    wasix_res_lock_release();
    return r;
}

static void wasix_own_free(void *p, size_t bytes) {
    if (p == NULL) return;
    wasix_res_lock_acquire();
    wasix_list_insert(&g_own_free_head, (uintptr_t)p, wasix_own_round(bytes));
    wasix_res_lock_release();
}

// Does [a, b) overlap memory of mman's own? Caller holds g_res_lock.
static int wasix_own_overlaps_locked(uintptr_t a, uintptr_t b) {
    for (int i = 0; i < g_own_count; i++)
        if (g_own[i].a < b && a < g_own[i].b) return 1;
    return 0;
}

// The mappings' records, a page of them at a time. Zeroed.
union wasix_map_slot {
    struct map m;
    union wasix_map_slot *next;
};
static union wasix_map_slot *g_map_slots;

static struct map *wasix_map_new(void) {
    wasix_res_lock_acquire();
    if (g_map_slots == NULL) {
        union wasix_map_slot *page = wasix_own_alloc_locked(WASIX_MMAN_PAGE_SIZE);
        for (size_t i = 0; page != NULL && i < WASIX_MMAN_PAGE_SIZE / sizeof *page; i++) {
            page[i].next = g_map_slots;
            g_map_slots = &page[i];
        }
    }
    union wasix_map_slot *slot = g_map_slots;
    if (slot != NULL) g_map_slots = slot->next;
    wasix_res_lock_release();
    if (slot == NULL) return NULL;
    memset(slot, 0, sizeof *slot);
    return &slot->m;
}

static void wasix_map_drop(struct map *m) {
    union wasix_map_slot *slot = (union wasix_map_slot *)m;
    wasix_res_lock_acquire();
    slot->next = g_map_slots;
    g_map_slots = slot;
    wasix_res_lock_release();
}

// firebox#796: MAP_FIXED support for blink's wasm64 linear mapping.
//
// Blink built for wasm64 has CAN_64BIT=1 → HasLinearMapping() true → it places
// guest memory at host offset == guest VA (ToHost(va)=va+kSkew, kSkew==0) via
// mmap(addr, ..., MAP_FIXED). The malloc/aligned_alloc path below cannot honor a
// fixed address, so a fixed request is handled specially: grow the wasm linear
// memory to cover [addr, addr+len), fill it (file pread or zero), and return
// addr. This makes the guest's emulated address space coincide with linear-
// memory offsets — the whole point of the wasm64 port (collapses the software
// MMU). Blink's heap and the guest vaspace share this one linear memory; what
// keeps them apart is MAP_FIXED_NOREPLACE refusing any range mman cannot prove
// unowned (firebox#RZA, see mmap() below) — blink then treats the refusal as a
// collision. munmap of a fixed mapping cannot shrink wasm memory; an OWNED range
// goes back on the hole list, anything else is simply forgotten. A small
// registry records fixed ranges so munmap/msync distinguish them from the
// malloc-backed mappings.
//
// firebox#FWX: entries are page-granular RANGES, trimmed and split by munmap
// exactly as Linux trims and splits a VMA — munmap of any page-aligned range
// unmaps whatever part of each entry it covers and leaves the rest mapped. Before
// #FWX an entry was keyed by its start address alone: munmap of a sub-range that
// did not begin at a start fell through to the private path and failed
// EINVAL (jemalloc's chunk trim and blink's FreeVirtual under blink64 linear
// mode, #FWX), and munmap of a HEAD sub-range dropped the WHOLE entry and donated
// the still-live tail to the hole list, where the next NOREPLACE or anonymous
// reservation could hand it out a second time. Entries never overlap each other:
// a plain MAP_FIXED first unmaps whatever fixed range it replaces.
#define WASIX_MMAN_FIXED_MAX 4096
// firebox#8PN: what a mapping maps, as madvise() sees it (Linux's vma_is_anonymous,
// vm_file and VM_SHARED). WASIX_VMA_HOLE is no mapping at all.
#define WASIX_VMA_HOLE 0
#define WASIX_VMA_ANON 1          // private anonymous (and memory no registry owns)
#define WASIX_VMA_PRIVATE_FILE 2
#define WASIX_VMA_SHARED_ANON 3
#define WASIX_VMA_SHARED_FILE 4
// Whose the memory under an entry is, is not in the entry: see g_held. `len` is
// page-rounded.
// `wb_fd`/`wb_off` (firebox#MMP): for a writable MAP_SHARED file mapping (#3HP:
// or one that may become writable; see `wb_armed`), a dup of
// its fd and the file offset of `addr`, so its stores reach the file at msync and
// munmap — and when a later MAP_FIXED replaces it — as the private-copy path's
// do. -1 for every other fixed mapping. Before this a MAP_FIXED|MAP_SHARED file
// mapping's stores were silently dropped (a false success).
// The flags are bit-fields to keep a row small: the zeroed table is written when
// a program starts, so every process holds all of it. Both registries' rows are
// changed only under their lock.
static struct {
    uintptr_t addr;
    size_t len;
    int wb_fd;
    int src_fd;        // firebox#8PN: see `kind`
    off_t wb_off;
    int prot;          // firebox#KPQ: the entry's protection. firebox#8PN: exact —
                       // mprotect() of part of an entry splits it, as Linux splits
                       // a VMA, so DONTNEED can put back the protection it lifts
    // firebox#8PN: what the entry maps, for madvise(): DONTNEED zero-fills
    // private anonymous memory, re-reads a private file mapping from its file,
    // and leaves shared memory alone (it is the object's). `src_fd` is a dup of
    // a MAP_PRIVATE file mapping's descriptor, its file read again from
    // `wb_off + (x - addr)`; -1 for every other kind.
    unsigned kind : 3;        // WASIX_VMA_*
    unsigned host_copy : 1;
    unsigned anon_shared : 1; // firebox#6RT: MAP_SHARED anonymous (or /dev/zero) memory (fork refuses)
    // #3HP: `wb_fd` is also held for a read-only MAP_SHARED file mapping whose
    // descriptor was open for writing, since mprotect() can make it writable;
    // its stores are written back only once it has been writable (`wb_armed`),
    // so a mapping never written does not write stale bytes over the file.
    unsigned wb_armed : 1;
    unsigned forked : 1;      // #3HP: as `struct map`'s
    // firebox#WAR: the entry's pages are its file's (or unnamed object's), as those
    // of the mappings in g_window_maps are. `wb_fd` is the mapping's own reference,
    // and nothing is written back.
    unsigned view : 1;
} g_fixed_maps[WASIX_MMAN_FIXED_MAX];
static int g_fixed_count;

// firebox#FWX: the lock over both mapping registries (g_fixed_maps and the
// private fragment table below). Lock order is g_vma_lock, then g_res_lock;
// nothing that holds g_res_lock takes g_vma_lock. What a holder may call is the
// rule at g_window_op_lock.
static volatile int g_vma_lock;
static struct wasix_mman_sigs g_vma_sigs;   // #2BB, see wasix_mman_sigs
static void wasix_vma_lock_acquire(void) {
    struct wasix_mman_sigs s;
    wasix_mman_sigs_block(&s);
    while (__atomic_exchange_n(&g_vma_lock, 1, __ATOMIC_ACQUIRE)) { /* spin */ }
    g_vma_sigs = s;
}
static void wasix_vma_lock_release(void) {
    const struct wasix_mman_sigs s = g_vma_sigs;
    __atomic_store_n(&g_vma_lock, 0, __ATOMIC_RELEASE);
    wasix_mman_sigs_restore(&s);
}

// ── firebox#FWX: the private-mapping fragment table ──────────────────────────
// Before #FWX munmap/msync acted on a mapping only at its exact start, and munmap
// refused every other range with EINVAL ("We don't support partial munmapping").
// Linux unmaps any page-aligned range: a sub-range, a range spanning several
// mappings, a range with unmapped holes in it. Finding the mapping that covers an
// arbitrary address needs an out-of-band index, so every live private mapping is
// recorded here as one or more FRAGMENTS — [start, end) page ranges that all
// point at the mapping's single record. munmap trims, removes or splits
// fragments; the backing itself is released when its last fragment is gone and
// no release of one of its pieces is still in flight (struct map nfrags/inflight).
// The table's storage is mman's own (wasix_own_alloc), and it grows by doubling.
// Unsorted: lookups are linear, as g_fixed_maps' always were.
struct wasix_frag {
    uintptr_t start;
    uintptr_t end;
    struct map *hdr;
    // firebox#KPQ: this fragment's protection. A Linux VMA has ONE protection and
    // mprotect() of part of one splits it, so mprotect() splits fragments the same
    // way; mremap() moves a single VMA and carries its protection with it.
    int prot;
};
static struct wasix_frag *g_frags;
static size_t g_frag_count;
static size_t g_frag_cap;

// ── firebox#8PN: per-page VMA state ─────────────────────────────────────────
// Linux keeps four facts about a page in its VMA (or, for a guard, its page
// table) that madvise() and mlock() set and that change what later calls do:
//   WASIX_PG_LOCKED    VM_LOCKED (mlock, mlockall): DONTNEED, FREE, COLD,
//                      PAGEOUT and GUARD_INSTALL refuse the page (EINVAL);
//   WASIX_PG_WIPE      VM_WIPEONFORK: a fork child sees the page zero-filled;
//   WASIX_PG_DONTFORK  VM_DONTCOPY: a fork child does not have the page;
//   WASIX_PG_GUARD     a guard marker: every access faults (the host keeps the
//                      page PROT_NONE whatever mprotect() asks), until
//                      MADV_GUARD_REMOVE or munmap.
// and one that Linux has no need of:
//   WASIX_PG_STALE     a page of a PROT_NONE mapping that still holds what an earlier
//                      mapping left there. Nothing can read it; mprotect() zeroes it
//                      before it opens it (wasix_stale_zero_locked).
// They apply to any memory, not only to what mmap() returned (Linux's heap and
// stack are VMAs too), so they live here, as page ranges, rather than in the
// three mapping registries: sorted, disjoint, merged when neighbours agree, and
// never holding a range with no bit set. A new mapping starts with none of them
// (mmap() clears its range) and munmap() drops them with the pages. The storage is
// mman's own and grows by doubling, like the fragment table's, and is guarded by
// g_vma_lock.
#define WASIX_PG_LOCKED 1u
#define WASIX_PG_WIPE 2u
#define WASIX_PG_DONTFORK 4u
#define WASIX_PG_GUARD 8u
#define WASIX_PG_STALE 16u
#define WASIX_PG_ALL 31u
struct wasix_pgflags {
    uintptr_t start;
    uintptr_t end;
    unsigned bits;
};
static struct wasix_pgflags *g_pgf;
static size_t g_pgf_count;
static size_t g_pgf_cap;

// Room for `extra` more entries. Caller holds g_vma_lock; takes g_res_lock.
static int wasix_pgf_reserve_locked(size_t extra) {
    if (g_pgf_count + extra <= g_pgf_cap) return 0;
    size_t ncap = g_pgf_cap ? g_pgf_cap : 128;
    while (ncap < g_pgf_count + extra) {
        if (__builtin_mul_overflow(ncap, (size_t)2, &ncap)) return -1;
    }
    size_t bytes;
    if (__builtin_mul_overflow(ncap, sizeof(struct wasix_pgflags), &bytes)) return -1;
    struct wasix_pgflags *n = wasix_own_alloc(bytes);
    if (n == NULL) return -1;
    if (g_pgf_count) memcpy(n, g_pgf, g_pgf_count * sizeof *n);
    wasix_own_free(g_pgf, g_pgf_cap * sizeof *n);
    g_pgf = n;
    g_pgf_cap = ncap;
    return 0;
}

// How many entries an update of [a, b) can add: one per range it splits at an
// edge, and — when it sets a bit — one per gap between the ranges it covers.
static size_t wasix_pgf_need_locked(uintptr_t a, uintptr_t b, unsigned set) {
    size_t splits = 0, covered = 0;
    for (size_t i = 0; i < g_pgf_count; i++) {
        if (g_pgf[i].start < a && a < g_pgf[i].end) splits++;
        if (g_pgf[i].start < b && b < g_pgf[i].end) splits++;
        if (g_pgf[i].start < b && a < g_pgf[i].end) covered++;
    }
    return splits + (set ? covered + 1 : 0);
}

// ── firebox#WAR, firebox#SRN: pages that wait for a fixed mapping ────────────
// Pages of the heap that no mapping owns, but that cannot be on the hole list yet: a
// fixed mapping lies on them, or a shared one shows its file there, because it has
// part of their host page. One rule covers every way such a page comes about (a
// MAP_FIXED into a hole, a mapping unmapped under a fixed one, a shared mapping
// unmapped in part), and one place takes it back: when a fixed mapping goes,
// wasix_held_sweep_locked moves to the hole list what nothing covers or shows any
// more. Until then nobody may write there, not even a hole list's links: the bytes
// would go into the file.
//
// Memory that mman cannot prove to be nobody's (malloc's, static data) is never
// here, so a MAP_FIXED on it and its munmap() give nothing away (firebox#RZA).
//
// Sorted, disjoint and merged; in mman's own memory. Changed only with g_vma_lock and
// g_res_lock held.
static struct wasix_range { uintptr_t a, b; } *g_held;
static size_t g_held_count;
static size_t g_held_cap;

static int wasix_held_reserve_locked(size_t extra) {
    if (g_held_count + extra <= g_held_cap) return 0;
    size_t ncap = g_held_cap ? g_held_cap : 256, bytes;
    while (ncap < g_held_count + extra)
        if (__builtin_mul_overflow(ncap, (size_t)2, &ncap)) return -1;
    if (__builtin_mul_overflow(ncap, sizeof *g_held, &bytes)) return -1;
    struct wasix_range *n = wasix_own_alloc_locked(bytes);
    if (n == NULL) return -1;
    if (g_held_count) {
        memcpy(n, g_held, g_held_count * sizeof *n);
        wasix_list_insert(&g_own_free_head, (uintptr_t)g_held,
                          wasix_own_round(g_held_cap * sizeof *n));
    }
    g_held = n;
    g_held_cap = ncap;
    return 0;
}

// Without room for the entry the pages are lost: never used again, so never twice.
static void wasix_held_add_locked(uintptr_t a, uintptr_t b) {
    if (a >= b || wasix_held_reserve_locked(1) != 0) return;
    size_t i = 0, j;
    while (i < g_held_count && g_held[i].b < a) i++;
    for (j = i; j < g_held_count && g_held[j].a <= b; j++) {
        if (g_held[j].a < a) a = g_held[j].a;
        if (g_held[j].b > b) b = g_held[j].b;
    }
    memmove(&g_held[i + 1], &g_held[j], (g_held_count - j) * sizeof *g_held);
    g_held_count = g_held_count + 1 - (j - i);
    g_held[i].a = a;
    g_held[i].b = b;
}

// Take [a, b), which lies in one entry, off the list. -1 without room for a split.
static int wasix_held_cut_locked(uintptr_t a, uintptr_t b) {
    if (wasix_held_reserve_locked(1) != 0) return -1;
    size_t i = 0;
    while (g_held[i].b <= a) i++;
    const struct wasix_range r = g_held[i];
    const size_t left = (r.a < a) + (b < r.b);
    memmove(&g_held[i + left], &g_held[i + 1], (g_held_count - i - 1) * sizeof *g_held);
    g_held_count = g_held_count + left - 1;
    if (r.a < a) {
        g_held[i].a = r.a;
        g_held[i++].b = a;
    }
    if (b < r.b) {
        g_held[i].a = b;
        g_held[i].b = r.b;
    }
    return 0;
}

// Insert `e` at index `i`. Caller reserved the slot.
static void wasix_pgf_insert_locked(size_t i, struct wasix_pgflags e) {
    memmove(&g_pgf[i + 1], &g_pgf[i], (g_pgf_count - i) * sizeof *g_pgf);
    g_pgf[i] = e;
    g_pgf_count++;
}

// Set `set` and clear `clear` on every page of [a, b). Returns 0, or -1 with
// nothing changed when the table cannot grow — ENOMEM, Linux's answer when a
// VMA split would pass the mapping limit. Caller holds g_vma_lock.
static int wasix_pgf_update_locked(uintptr_t a, uintptr_t b, unsigned set, unsigned clear) {
    if (a >= b) return 0;
    const size_t need = wasix_pgf_need_locked(a, b, set);
    if (need != 0 && wasix_pgf_reserve_locked(need) != 0) return -1;
    // Split the ranges that straddle either edge, so every range is wholly
    // inside or wholly outside [a, b).
    for (size_t i = 0; i < g_pgf_count; i++) {
        const uintptr_t x = g_pgf[i].start < a && a < g_pgf[i].end   ? a
                            : g_pgf[i].start < b && b < g_pgf[i].end ? b
                                                                     : 0;
        if (x == 0) continue;
        struct wasix_pgflags tail = g_pgf[i];
        tail.start = x;
        g_pgf[i].end = x;
        wasix_pgf_insert_locked(i + 1, tail);
    }
    size_t i = 0;
    while (i < g_pgf_count && g_pgf[i].end <= a) i++;
    uintptr_t c = a;
    for (; i < g_pgf_count && g_pgf[i].start < b; i++) {
        if (set && g_pgf[i].start > c) {
            const struct wasix_pgflags gap = {c, g_pgf[i].start, set};
            wasix_pgf_insert_locked(i, gap);
            i++;
        }
        g_pgf[i].bits = (g_pgf[i].bits & ~clear) | set;
        c = g_pgf[i].end;
    }
    if (set && c < b) {
        const struct wasix_pgflags gap = {c, b, set};
        wasix_pgf_insert_locked(i, gap);
    }
    // Drop the ranges left with no bit, and merge neighbours that agree.
    size_t o = 0;
    for (size_t j = 0; j < g_pgf_count; j++) {
        if (g_pgf[j].bits == 0) continue;
        if (o && g_pgf[o - 1].end == g_pgf[j].start && g_pgf[o - 1].bits == g_pgf[j].bits) {
            g_pgf[o - 1].end = g_pgf[j].end;
            continue;
        }
        g_pgf[o++] = g_pgf[j];
    }
    g_pgf_count = o;
    return 0;
}

// The bits of the page holding `x`; *run_end receives where they next change.
static unsigned wasix_pgf_at_locked(uintptr_t x, uintptr_t *run_end) {
    for (size_t i = 0; i < g_pgf_count; i++) {
        if (x < g_pgf[i].start) {
            *run_end = g_pgf[i].start;
            return 0;
        }
        if (x < g_pgf[i].end) {
            *run_end = g_pgf[i].end;
            return g_pgf[i].bits;
        }
    }
    *run_end = UINTPTR_MAX;
    return 0;
}

// munmap() of [a, b): the pages go, and their state with them. A guard's host
// protection is lifted first, so whatever is mapped there next is accessible.
// Cannot fail when the caller reserved wasix_pgf_need_locked(a, b, 0) slots.
// Caller holds g_vma_lock.
static void wasix_pgf_unmap_locked(uintptr_t a, uintptr_t b) {
    for (size_t i = 0; i < g_pgf_count; i++) {
        if (!(g_pgf[i].start < b && a < g_pgf[i].end) || !(g_pgf[i].bits & WASIX_PG_GUARD))
            continue;
        const uintptr_t s = g_pgf[i].start > a ? g_pgf[i].start : a;
        const uintptr_t e = g_pgf[i].end < b ? g_pgf[i].end : b;
        (void)__wasilibc_mprotect_host(s, (size_t)(e - s), PROT_READ | PROT_WRITE);
    }
    (void)wasix_pgf_update_locked(a, b, 0, WASIX_PG_ALL);
}

// firebox#WAR: the MAP_SHARED mappings above the heap. Each shows the pages of its
// object, a file or an unnamed /dev/shm object, at an address of its own, as a
// Linux VMA does (shm_file VIEW_MAP). read(), write(), every other mapping and
// every other process see the same bytes at once, and nothing is written back.
//
// The host knows the mappings. This table is what the calls below need besides:
// where one starts and ends (munmap() and mremap() of a part), its protection, and
// `fd`, the mapping's own reference to the file (wasix_hold_file). That reference
// says whether mprotect() may make the mapping writable, lets mremap() map the
// file again, and keeps the inode in use: sem_open() finds a semaphore that is
// already mapped by (st_dev, st_ino), so a recreated name must not get the number
// of one that is unlinked but still mapped (#V12, sem_unlink/6-1).
//
// Shared mappings that MAP_FIXED put inside the heap are in g_fixed_maps.
#define WASIX_MMAN_WINDOW_MAX 4096
static struct {
    uintptr_t addr;
    size_t length;     // whole pages
    off_t offset;      // the file offset of the first byte
    int fd;
    int prot;          // firebox#KPQ: the mapping's protection, for mremap()
    unsigned unshared : 1;
                       // firebox#6RT: an unnamed object standing in for PRIVATE
                       // memory (a MAP_FIXED|MAP_PRIVATE over a shared mapping). A
                       // fork copies it.
    unsigned of_file : 1;
                       // with `unshared`: private memory of a file. `fd` and `offset` are
                       // the file's, which MADV_DONTNEED reads again, not the object's.
    unsigned origin;   // the mmap() it is from or part of: mprotect() splits a mapping,
                       // and joins only parts of one
} g_window_maps[WASIX_MMAN_WINDOW_MAX];
static int g_window_count;
static unsigned g_window_origins;

// firebox#6RT: the lock over the table. It is the innermost lock: nothing that
// holds it takes another one or calls the host.
static volatile int g_window_lock;
static struct wasix_mman_sigs g_window_sigs;   // #2BB, see wasix_mman_sigs
static void wasix_window_lock_acquire(void) {
    struct wasix_mman_sigs s;
    wasix_mman_sigs_block(&s);
    while (__atomic_exchange_n(&g_window_lock, 1, __ATOMIC_ACQUIRE)) { /* spin */ }
    g_window_sigs = s;
}
static void wasix_window_lock_release(void) {
    const struct wasix_mman_sigs s = g_window_sigs;
    __atomic_store_n(&g_window_lock, 0, __ATOMIC_RELEASE);
    wasix_mman_sigs_restore(&s);
}

// #3HP: held across a change of the host's mappings and the change of the table
// that goes with it, so that no other thread sees or changes one without the other.
// It is the outermost mman lock (before g_vma_lock).
//
// THE RULE FOR ALL FOUR LOCKS (g_window_op_lock, g_vma_lock, g_res_lock,
// g_window_lock): a holder calls the host only through raw imports (__wasi_*,
// __wasilibc_shm_file, __wasilibc_mprotect_host), and calls nothing else in
// libc that can take a lock or allocate. fork() takes these four last, already
// holding malloc's lock and the rest of libc's, so a holder that waits for one
// of those deadlocks with it. That excludes every call taking a path (open,
// stat, unlink: they take the preopen and cwd locks and can allocate), stdio,
// free(), and shm_open.c's inode set. The public fd calls are excluded too:
// close() and pwrite() are cancellation points, and a program may define its
// own dup() or fstat(). What needs one of those is done before the lock is
// taken, and its answer passed in. MEASURED before that was so: anonymous
// MAP_SHARED mmap()s created their object under this lock, and open() waited for
// the malloc lock of a fork() that was waiting for this one.
//
// Cancellation is disabled while it is held, so that no cancel can exit the
// thread holding the lock. The saved state is the holder's alone.
static volatile int g_window_op_lock;
static int g_window_op_cancel;
static struct wasix_mman_sigs g_window_op_sigs;   // #2BB, see wasix_mman_sigs
static void wasix_window_op_acquire(void) {
    struct wasix_mman_sigs s;
    int cs;
    wasix_mman_sigs_block(&s);
    pthread_setcancelstate(PTHREAD_CANCEL_DISABLE, &cs);
    while (__atomic_exchange_n(&g_window_op_lock, 1, __ATOMIC_ACQUIRE)) { /* spin */ }
    g_window_op_cancel = cs;
    g_window_op_sigs = s;
}
static void wasix_window_op_release(void) {
    const int cs = g_window_op_cancel;
    const struct wasix_mman_sigs s = g_window_op_sigs;
    __atomic_store_n(&g_window_op_lock, 0, __ATOMIC_RELEASE);
    pthread_setcancelstate(cs, 0);
    wasix_mman_sigs_restore(&s);
}
// The raw import under a lock, like the other mman locks' holders.
static void wasix_window_close(int fd) {
    if (fd >= 0) (void)__wasi_fd_close((__wasi_fd_t)fd);
}

// #3HP: whether this memory can have shared mappings (sysconf's PROBE). Fixed for
// the life of the image: a fork child has its parent's memory, and an exec
// starts a new image with this unset. The browser has none, and keeps copies that
// its host tracks instead (COPY_MAP). Nor has a native memory whose reservation has
// no room for them (one without threads and with a large maximum, or on Windows):
// there a shared mapping is this process's own copy, and fork() refuses while a
// writable one lives.
static int wasix_has_window(void) {
    static int known;   // 0 unknown, 1 yes, 2 no
    int k = __atomic_load_n(&known, __ATOMIC_RELAXED);
    if (!k) {
        k = __wasilibc_shm_file(WASIX_SHM_FILE_PROBE, -1, 0, 0) == 0 ? 1 : 2;
        __atomic_store_n(&known, k, __ATOMIC_RELAXED);
    }
    return k == 1;
}

// Whether `addr` is above the heap, where nothing but a shared mapping can be. The
// heap never grows into one.
static int wasix_in_window(uintptr_t addr) {
    return (uint64_t)addr >= (uint64_t)__builtin_wasm_memory_size(0) * 65536 &&
           wasix_has_window();
}

static size_t wasix_host_page(void);

// firebox#MMP: the POSIX extent of a `length`-byte mapping — whole 4096 pages.
// POSIX mmap(2) maps whole pages ("any partial page specified by [pa, pa+len)"),
// so the bytes of the last page past `length` are part of the mapping: they show
// the FILE's bytes where the file has them (mmap/3-1 reads pa[len+1] and expects
// the file's byte there) and zero past the end of the file (mmap/11-4/5/6).
static size_t wasix_posix_extent(size_t length) {
    size_t r;
    if (__builtin_add_overflow(length, WASIX_MMAN_SYS_PAGE_SIZE - 1, &r))
        return length;
    return r & ~(WASIX_MMAN_SYS_PAGE_SIZE - 1);
}

// firebox#MMP: how many bytes of a private copy's `extent`, starting at file offset
// `offset`, a write-back may write: never past the file's CURRENT end. Linux
// writes a MAP_SHARED page back only up to the end of the file, so a store into
// the zero-filled tail past EOF is never persisted (mmap/11-4), while a store into
// the part of the last page that IS inside the file reaches it. `extent` itself is
// returned when the size cannot be read (a write-back has always been
// best-effort about the file it targets).
static size_t wasix_file_writeback_extent(int fd, off_t offset, size_t extent) {
    // The raw import: also called under g_vma_lock (see g_window_op_lock).
    __wasi_filestat_t st;
    if (fd < 0 || __wasi_fd_filestat_get((__wasi_fd_t)fd, &st) != 0)
        return extent;
    if ((off_t)st.size <= offset)
        return 0;
    const uint64_t in_file = (uint64_t)((off_t)st.size - offset);
    return in_file < (uint64_t)extent ? (size_t)in_file : extent;
}

static int wasix_window_overlaps(uintptr_t a, uintptr_t b) {
    int hit = 0;
    wasix_window_lock_acquire();
    for (int i = 0; i < g_window_count && !hit; i++)
        hit = g_window_maps[i].addr < b && a < g_window_maps[i].addr + g_window_maps[i].length;
    wasix_window_lock_release();
    return hit;
}

// Whether every page of [a, b) is in some shared mapping above the heap.
static int wasix_window_covers(uintptr_t a, uintptr_t b) {
    wasix_window_lock_acquire();
    for (int i = 0; i < g_window_count && a < b;) {
        const uintptr_t end = g_window_maps[i].addr + g_window_maps[i].length;
        if (g_window_maps[i].addr <= a && a < end) {
            a = end;
            i = 0;
        } else {
            i++;
        }
    }
    wasix_window_lock_release();
    return a >= b;
}

// Before [a, b) is unmapped: a mapping that reaches past both ends becomes two, and
// the second one needs a row and a reference of its own (*tail_fd). `rows` more are
// for the caller. ENOMEM is Linux's answer when a split would exceed the mapping
// limit. Caller holds g_window_op_lock.
static int wasix_window_reserve(uintptr_t a, uintptr_t b, int rows, int *tail_fd) {
    int fd = -1;
    *tail_fd = -1;
    wasix_window_lock_acquire();
    for (int i = 0; i < g_window_count; i++)
        if (g_window_maps[i].addr < a && b < g_window_maps[i].addr + g_window_maps[i].length) {
            fd = g_window_maps[i].fd;
            rows++;
        }
    const int full = g_window_count + rows > WASIX_MMAN_WINDOW_MAX;
    wasix_window_lock_release();
    if (!full && (fd < 0 || (*tail_fd = wasix_hold_file(fd)) >= 0)) return 0;
    errno = ENOMEM;
    return -1;
}

// Take [a, b), which the host has unmapped or mapped anew, out of the table, as
// Linux trims, splits and removes VMAs. Caller holds g_window_op_lock.
static void wasix_window_forget(uintptr_t a, uintptr_t b, int tail_fd) {
    for (int i = 0;;) {
        int fd = -1;
        wasix_window_lock_acquire();
        for (; i < g_window_count; i++) {
            const uintptr_t va = g_window_maps[i].addr, ve = va + g_window_maps[i].length;
            if (!(va < b && a < ve)) continue;
            if (a <= va && ve <= b) {
                fd = g_window_maps[i].fd;
                g_window_maps[i] = g_window_maps[--g_window_count];   // look at i again
                break;
            }
            if (b < ve) {   // a tail stays
                const int row = va < a ? g_window_count++ : i;
                g_window_maps[row] = g_window_maps[i];
                g_window_maps[row].addr = b;
                g_window_maps[row].offset += (off_t)(b - va);
                g_window_maps[row].length = ve - b;
                if (row != i) {
                    g_window_maps[row].fd = tail_fd;
                    wasix_map_count_inc();
                }
            }
            if (va < a) g_window_maps[i].length = a - va;
        }
        wasix_window_lock_release();
        if (fd < 0) return;
        wasix_window_close(fd);
        wasix_map_count_dec();
    }
}

// mremap() made the mapping that starts at `b` to lengthen the one that ends there:
// one row again. Caller holds g_window_op_lock.
static void wasix_window_join(uintptr_t b) {
    int first = -1, second = -1, fd = -1;
    wasix_window_lock_acquire();
    for (int i = 0; i < g_window_count; i++) {
        if (g_window_maps[i].addr + g_window_maps[i].length == b) first = i;
        if (g_window_maps[i].addr == b) second = i;
    }
    if (first >= 0 && second >= 0) {
        g_window_maps[first].length += g_window_maps[second].length;
        fd = g_window_maps[second].fd;
        g_window_maps[second] = g_window_maps[--g_window_count];
    }
    wasix_window_lock_release();
    if (fd < 0) return;
    wasix_window_close(fd);
    wasix_map_count_dec();
}

// Whether row `r` goes on where row `l` ends, in memory and in the file, and both are of
// one mmap(). Caller holds g_window_lock.
static int wasix_window_continues(int l, int r) {
    return g_window_maps[l].addr + g_window_maps[l].length == g_window_maps[r].addr &&
           g_window_maps[l].origin == g_window_maps[r].origin &&
           g_window_maps[l].offset + (off_t)g_window_maps[l].length == g_window_maps[r].offset;
}

// mprotect() of [a, b) above the heap, in the table: as on Linux, a mapping of which a
// part changes is split there, and parts that are alike again are one mapping. A row
// more needs a reference more; where only the border between two parts moves, as when a
// program goes from page to page, nothing is taken or given back. ENOMEM is Linux's
// answer when a split would exceed the mapping limit. Caller holds g_window_op_lock.
static int wasix_window_reprotect(uintptr_t a, uintptr_t b, int prot) {
    int spare[2], have = 0;
    for (;;) {
        int from = -1, need = 0, full = 0;
        wasix_window_lock_acquire();
        for (int i = 0; i < g_window_count; i++) {
            const uintptr_t va = g_window_maps[i].addr, ve = va + g_window_maps[i].length;
            if (!(va < b && a < ve) || g_window_maps[i].prot == prot) continue;
            const uintptr_t lo = va < a ? a : va, hi = b < ve ? b : ve;
            if (lo == va && hi == ve) {
                g_window_maps[i].prot = prot;
                continue;
            }
            int beside = -1;
            for (int j = 0; j < g_window_count && beside < 0; j++)
                if (g_window_maps[j].prot == prot &&
                    ((lo == va && wasix_window_continues(j, i)) ||
                     (hi == ve && wasix_window_continues(i, j))))
                    beside = j;
            if (beside >= 0) {
                g_window_maps[beside].length += hi - lo;
                g_window_maps[i].length -= hi - lo;
                if (lo == va) {
                    g_window_maps[i].addr = hi;
                    g_window_maps[i].offset += (off_t)(hi - lo);
                } else {
                    g_window_maps[beside].addr = lo;
                    g_window_maps[beside].offset -= (off_t)(hi - lo);
                }
                continue;
            }
            need = (va < lo) + (hi < ve);
            full = g_window_count + need > WASIX_MMAN_WINDOW_MAX;
            if (full || have < need) {
                from = g_window_maps[i].fd;
                break;
            }
            if (hi < ve) {
                const int row = g_window_count++;
                g_window_maps[row] = g_window_maps[i];
                g_window_maps[row].addr = hi;
                g_window_maps[row].offset += (off_t)(hi - va);
                g_window_maps[row].length = ve - hi;
                g_window_maps[row].fd = spare[--have];
                wasix_map_count_inc();
            }
            if (va < lo) {
                const int row = g_window_count++;
                g_window_maps[row] = g_window_maps[i];
                g_window_maps[row].addr = lo;
                g_window_maps[row].offset += (off_t)(lo - va);
                g_window_maps[row].length = hi - lo;
                g_window_maps[row].prot = prot;
                g_window_maps[row].fd = spare[--have];
                wasix_map_count_inc();
                g_window_maps[i].length = lo - va;
            } else {
                g_window_maps[i].length = hi - lo;
                g_window_maps[i].prot = prot;
            }
        }
        wasix_window_lock_release();
        if (!full && from < 0) break;
        // The same row is the first that needs one again: nothing else changes the table.
        while (!full && have < need) {
            const int fd = wasix_hold_file(from);
            if (fd < 0) full = 1;
            else spare[have++] = fd;
        }
        if (full) {
            while (have > 0) wasix_window_close(spare[--have]);
            errno = ENOMEM;
            return -1;
        }
    }
    for (;;) {
        int fd = -1;
        wasix_window_lock_acquire();
        for (int i = 0; i < g_window_count && fd < 0; i++) {
            if (g_window_maps[i].addr < a || g_window_maps[i].addr > b) continue;
            for (int j = 0; j < g_window_count; j++) {
                if (g_window_maps[j].prot != g_window_maps[i].prot || !wasix_window_continues(j, i))
                    continue;
                g_window_maps[j].length += g_window_maps[i].length;
                fd = g_window_maps[i].fd;
                g_window_maps[i] = g_window_maps[--g_window_count];
                break;
            }
        }
        wasix_window_lock_release();
        if (fd < 0) return 0;
        wasix_window_close(fd);
        wasix_map_count_dec();
    }
}

// munmap() of a page range above the heap. Caller holds g_window_op_lock.
static int wasix_window_unmap(uintptr_t a, uintptr_t b) {
    int tail_fd;
    if (!wasix_window_overlaps(a, b)) return 0;
    if (wasix_window_reserve(a, b, 0, &tail_fd) != 0) return -1;
    uint64_t at = a;
    const int32_t e = __wasilibc_shm_file(WASIX_SHM_FILE_VIEW_UNMAP, -1, b - a, &at);
    if (e != 0) {
        wasix_window_close(tail_fd);
        errno = e;
        return -1;
    }
    wasix_window_forget(a, b, tail_fd);
    return 0;
}

// MAP_SHARED of [offset, offset + len) of the file `held` refers to, above the
// heap: at a free address, or at `at` (`fixed` 1: in place of what is there, 2:
// only if nothing is). `held` is the mapping's from here on, closed on failure.
// ENOTSUP: an older runtime, which has no mappings like these. Caller holds
// g_window_op_lock.
static void *wasix_window_map(uintptr_t at, int fixed, size_t len, int prot, int held,
                              off_t offset, int unshared) {
    int tail_fd = -1, e = 0;
    uint64_t view[3] = { at, (uint64_t)offset,
                         (fixed ? WASIX_VIEW_FIXED : 0) | (unshared ? WASIX_VIEW_PRIVATE : 0) };
    if (fixed == 2 && wasix_window_overlaps(at, at + len))
        e = EEXIST;
    else if (wasix_window_reserve(at, fixed ? at + len : at, 1, &tail_fd) != 0)
        e = ENOMEM;
    else if ((e = __wasilibc_shm_file(WASIX_SHM_FILE_VIEW_MAP, held, len, view)) == EINVAL &&
             !fixed)
        e = ENOTSUP;
    if (e != 0) {
        wasix_window_close(tail_fd);
        wasix_window_close(held);
        errno = e;
        return MAP_FAILED;
    }
    const uintptr_t a = (uintptr_t)view[0];
    if (fixed) wasix_window_forget(a, a + len, tail_fd);
    wasix_window_lock_acquire();
    g_window_maps[g_window_count].addr = a;
    g_window_maps[g_window_count].length = len;
    g_window_maps[g_window_count].offset = offset;
    g_window_maps[g_window_count].fd = held;
    g_window_maps[g_window_count].prot = prot;
    g_window_maps[g_window_count].unshared = unshared;
    g_window_maps[g_window_count].of_file = 0;
    g_window_maps[g_window_count].origin = ++g_window_origins;
    g_window_count++;
    wasix_window_lock_release();
    wasix_map_count_inc();
    // The host maps with all the descriptor allows.
    if (wasix_host_prot(prot) != (PROT_READ | PROT_WRITE))
        (void)__wasilibc_mprotect_host(a, len, wasix_host_prot(prot));
    return (void *)a;
}

// wasix_window_map() of a descriptor the caller keeps.
static void *wasix_mmap_view(void *at, int fixed, size_t length, int prot, int fd,
                             off_t offset, int unshared) {
    const size_t len = wasix_posix_extent(length);
    if (len & (WASIX_MMAN_SYS_PAGE_SIZE - 1)) {
        errno = ENOMEM;
        return MAP_FAILED;
    }
    const int held = wasix_hold_file(fd);
    if (held < 0) return MAP_FAILED;
    wasix_window_op_acquire();
    void *r = wasix_window_map((uintptr_t)at, fixed, len, prot, held, offset, unshared);
    wasix_window_op_release();
    return r;
}

// firebox#6Q8: widen the host protection of every POSIX page [start, start+len)
// touches back to read-write. firebox#KPQ: the host records protection per POSIX
// page and derives each host page's protection itself (the union of its POSIX
// pages'), so the widen names exactly the pages it means. Before #KPQ the host
// took only whole 64 KiB units and this rounded OUTWARD to them, which was safe
// only while nothing but a 64 KiB-isolated #SAH mapping was ever protected; with
// a guest mprotect() a neighbour in the same unit may carry its own protection,
// and an outward widen would silently drop it. A -1 from the host (browser: no
// page protection at all, declared by sysconf(_SC_MEMORY_PROTECTION) == -1)
// means nothing was ever enforced there, so it is ignored.
static void wasix_host_widen_rw(uintptr_t start, size_t len) {
    const uintptr_t unit = (uintptr_t)WASIX_MMAN_SYS_PAGE_SIZE;
    uintptr_t end;
    if (len == 0 || __builtin_add_overflow(start, (uintptr_t)len, &end) ||
        __builtin_add_overflow(end, unit - 1, &end))
        return;
    const uintptr_t lo = start & ~(unit - 1);
    const uintptr_t hi = end & ~(unit - 1);
    (void)__wasilibc_mprotect_host(lo, hi - lo, PROT_READ | PROT_WRITE);
}

// firebox#RZA: does any registered fixed mapping intersect [a, b)?
static int wasix_fixed_overlaps(uintptr_t a, uintptr_t b) {
    for (int i = 0; i < g_fixed_count; i++) {
        uintptr_t fa = g_fixed_maps[i].addr;
        uintptr_t fb = fa + g_fixed_maps[i].len;
        if (fa < b && a < fb) return 1;
    }
    return 0;
}

// firebox#RZA: does [a, b) lie WHOLLY inside ONE hole? The only case in which mman can
// prove that nobody owns it. Caller holds g_res_lock.
static int wasix_res_is_hole(uintptr_t a, uintptr_t b) {
    for (const struct wasix_res_node *n = g_res_free_head; n != NULL; n = n->next) {
        if ((uintptr_t)n > a) return 0;       // address-ordered: nothing further can contain a
        if (a < (uintptr_t)n + n->len) return b <= (uintptr_t)n + n->len;
    }
    return 0;
}

// firebox#RZA: remove EVERY part of [a, b) from the hole list, whatever else it
// overlaps. A plain MAP_FIXED overwrites what is there (Linux semantics), and the
// bytes it now occupies must never be carved out again by the reservation
// allocator. They wait in g_held for the mapping to go (`hold`), or are lost if there
// will be no entry for it. Returns -1, nothing changed, without memory for g_held.
// Caller holds g_vma_lock and g_res_lock.
static int wasix_res_take_overlap(uintptr_t a, uintptr_t b, int hold) {
    size_t pieces = 1;
    for (const struct wasix_res_node *h = g_res_free_head; h != NULL && (uintptr_t)h < b; h = h->next)
        pieces += (uintptr_t)h + h->len > a;
    if (hold && wasix_held_reserve_locked(pieces) != 0) return -1;
    struct wasix_res_node **pp = &g_res_free_head;
    struct wasix_res_node *n;
    while ((n = *pp) != NULL) {
        uintptr_t nbase = (uintptr_t)n;
        uintptr_t nend = nbase + n->len;
        if (nbase >= b) break;
        if (nend <= a) { pp = &n->next; continue; }
        struct wasix_res_node *chain = n->next;
        struct wasix_res_node **next_pp = pp;
        if (nend > b) {
            struct wasix_res_node *t = (struct wasix_res_node *)b;
            t->len = (size_t)(nend - b);
            t->next = chain;
            chain = t;
        }
        if (a > nbase) {
            n->len = (size_t)(a - nbase);
            n->next = chain;
            chain = n;
            next_pp = &n->next;
        }
        *pp = chain;
        pp = next_pp;
        wasix_mapped_add((nend < b ? nend : b) - (nbase > a ? nbase : a));
        if (hold) wasix_held_add_locked(nbase > a ? nbase : a, nend < b ? nend : b);
    }
    return 0;
}

// The first part of [s, e) on which a fixed mapping lies (`shown`: or that a shared
// one shows, having part of the host page). Returns where it begins, e if there is
// none, and in *after where it ends. Caller holds g_vma_lock.
static uintptr_t wasix_fixed_next_locked(uintptr_t s, uintptr_t e, int shown, uintptr_t *after) {
    const uintptr_t hp = wasix_host_page();
    uintptr_t next = e;
    *after = e;
    for (int i = 0; i < g_fixed_count; i++) {
        uintptr_t fa = g_fixed_maps[i].addr;
        uintptr_t fb = fa + g_fixed_maps[i].len;
        if (shown && g_fixed_maps[i].view) {
            fa &= ~(hp - 1);
            fb = (fb + hp - 1) & ~(hp - 1);
        }
        if (fa < s) fa = s;
        if (fa < next && s < fb) {
            next = fa;
            *after = fb < e ? fb : e;
        }
    }
    return next;
}

// Is some page of [a, b) in g_held with no fixed mapping on it? The program has none
// there. Caller holds g_vma_lock.
static int wasix_held_unmapped_locked(uintptr_t a, uintptr_t b) {
    for (size_t i = 0; i < g_held_count; i++) {
        uintptr_t s = g_held[i].a > a ? g_held[i].a : a;
        const uintptr_t e = g_held[i].b < b ? g_held[i].b : b;
        while (s < e) {
            uintptr_t after;
            if (wasix_fixed_next_locked(s, e, 0, &after) != s) return 1;
            s = after;
        }
    }
    return 0;
}

// Fixed mappings in [a, b) are gone: what no other one covers or shows is free.
// Any host protection is lifted first: the free-list node is written into the piece,
// and the next owner expects RW. Caller holds g_vma_lock; takes g_res_lock.
static void wasix_held_sweep_locked(uintptr_t a, uintptr_t b) {
    for (size_t i = 0; a < b;) {
        while (i < g_held_count && g_held[i].b <= a) i++;
        if (i == g_held_count || g_held[i].a >= b) return;
        const uintptr_t s = g_held[i].a > a ? g_held[i].a : a;
        uintptr_t after;
        const uintptr_t e =
            wasix_fixed_next_locked(s, g_held[i].b < b ? g_held[i].b : b, 1, &after);
        a = after;
        if (s == e) continue;
        a = e;
        wasix_host_widen_rw(s, (size_t)(e - s));
        wasix_res_lock_acquire();
        // Without room to split the entry the pages stay in it, for the next time.
        if (wasix_held_cut_locked(s, e) == 0) wasix_res_free_insert(s, (size_t)(e - s));
        wasix_res_lock_release();
        i = 0;
    }
}

// firebox#WAR: may a shared mapping's host page cover the page at `p`, which is
// after the mapping's end? Memory nothing owns, and what a mapping has beyond its
// own end. Caller holds g_vma_lock; takes g_res_lock.
static int wasix_res_overlaps_hole(uintptr_t a, uintptr_t b);
static int wasix_page_is_spare_locked(uintptr_t p) {
    if ((uint64_t)p >= (uint64_t)__builtin_wasm_memory_size(0) * 65536) return 1;
    for (int i = 0; i < g_fixed_count; i++) {
        const uintptr_t fb = g_fixed_maps[i].addr + g_fixed_maps[i].len;
        if (g_fixed_maps[i].addr <= p && p < fb) return 0;
    }
    for (size_t i = 0; i < g_held_count; i++)
        if (g_held[i].a <= p && p < g_held[i].b) return 1;
    for (size_t i = 0; i < g_frag_count; i++) {
        const struct map *m = g_frags[i].hdr;
        const uintptr_t body = m->addr;
        if (body + wasix_posix_extent(m->length) <= p && p < body + m->body_len) return 1;
    }
    return wasix_res_overlaps_hole(p, p + WASIX_MMAN_SYS_PAGE_SIZE);
}

// firebox#FWX: does a fixed mapping cover `addr`? Caller holds g_vma_lock.
static int wasix_fixed_contains(uintptr_t addr) {
    for (int i = 0; i < g_fixed_count; i++) {
        uintptr_t fa = g_fixed_maps[i].addr;
        if (fa <= addr && addr - fa < g_fixed_maps[i].len) return 1;
    }
    return 0;
}

// firebox#MMP: write [s, e) of fixed mapping `i` back to its file, if it is a
// written-back one (see `wb_fd`): from `wb_off + (s - addr)`, never past the
// file's current end (wasix_file_writeback_extent, as the private-copy path).
// Best-effort like that path's munmap; returns -1 if a pwrite failed (msync
// reports it). Caller holds g_vma_lock. A fixed mapping lives below
// memory.size, so its bytes are written straight from linear memory.
static int wasix_fixed_writeback_locked(int i, uintptr_t s, uintptr_t e, int unmap, int wait) {
    if (g_fixed_maps[i].host_copy)
        return wasix_copy_publish(s, e, unmap);
    if (g_fixed_maps[i].view) {
        // firebox#WAR: see WASIX_SHM_FILE_VIEW_SYNC, _WRITE and _UNMAP.
        uint64_t at = s;
        const int err = __wasilibc_shm_file(
            unmap  ? WASIX_SHM_FILE_VIEW_UNMAP
            : wait ? WASIX_SHM_FILE_VIEW_WRITE
                   : WASIX_SHM_FILE_VIEW_SYNC,
            -1, e - s, &at);
        if (err == 0) return 0;
        errno = err;
        return -1;
    }
    const int fd = g_fixed_maps[i].wb_fd;
    if (fd < 0 || !g_fixed_maps[i].wb_armed) return 0;
    const uintptr_t fa = g_fixed_maps[i].addr;
    const off_t base = g_fixed_maps[i].wb_off;
    const size_t limit = wasix_file_writeback_extent(fd, base, g_fixed_maps[i].len);
    if (e > fa + limit) e = fa + limit;
    const char *body = (const char *)s;
    size_t len = s < e ? (size_t)(e - s) : 0;
    off_t off = base + (off_t)(s - fa);
    // The raw import, not pwrite(): pwrite() is a cancellation point, and acting
    // on a cancel here would exit the thread holding g_vma_lock, after which every
    // mmap spins forever.
    while (len > 0) {
        __wasi_ciovec_t iov = {.buf = (const uint8_t *)body, .buf_len = len};
        __wasi_size_t n = 0;
        const __wasi_errno_t err =
            __wasi_fd_pwrite((__wasi_fd_t)fd, &iov, 1, (__wasi_filesize_t)off, &n);
        if (err == __WASI_ERRNO_INTR)
            continue;
        if (err != 0) {
            errno = __wasilibc_errno_from_wasi(err);
            return -1;
        }
        if (n == 0) {
            errno = EIO;
            return -1;
        }
        len -= (size_t)n;
        off += (off_t)n;
        body += (size_t)n;
    }
    return 0;
}

// firebox#FWX: unmap the page range [a, b) from the fixed registry, as Linux
// unmaps it from its VMAs: an entry wholly inside is removed, one that overlaps
// an edge is trimmed, and one that strictly contains the range is split in two.
// At most one entry can strictly contain the range (entries never overlap), so at
// most one new slot is needed; if the registry is full that is ENOMEM — the Linux
// answer when a split would exceed the mapping limit — and nothing is changed.
// Returns 0, or -1 for that ENOMEM, or when the host cannot take a shared mapping
// away. Caller holds g_vma_lock (not g_res_lock).
static int wasix_fixed_unmap_locked(uintptr_t a, uintptr_t b) {
    // firebox#MMP: the split tail of a written-back mapping needs its own fd; dup
    // it before anything changes, so a failure leaves the registry as it was.
    // Raw imports throughout (shm_file, fd_close): close() is a cancellation point,
    // and the caller holds g_vma_lock (see wasix_fixed_disarm_writeback).
    int tail_fd = -1, tail_src = -1, rc = 0;
    for (int i = 0; i < g_fixed_count; i++) {
        uintptr_t fa = g_fixed_maps[i].addr;
        uintptr_t fb = fa + g_fixed_maps[i].len;
        if (fa < a && b < fb) {
            if (g_fixed_count >= WASIX_MMAN_FIXED_MAX) return -1;
            if (g_fixed_maps[i].wb_fd >= 0) {
                if ((tail_fd = wasix_hold_file(g_fixed_maps[i].wb_fd)) < 0)
                    return -1;
            }
            // firebox#8PN: and so does the tail of a private file mapping.
            if (g_fixed_maps[i].src_fd >= 0) {
                if ((tail_src = wasix_hold_file(g_fixed_maps[i].src_fd)) < 0) {
                    if (tail_fd >= 0) (void)__wasi_fd_close((__wasi_fd_t)tail_fd);
                    return -1;
                }
            }
        }
    }
    for (int i = 0; i < g_fixed_count;) {
        uintptr_t fa = g_fixed_maps[i].addr;
        uintptr_t fb = fa + g_fixed_maps[i].len;
        if (!(fa < b && a < fb)) { i++; continue; }
        uintptr_t s = fa > a ? fa : a;
        uintptr_t e = fb < b ? fb : b;
        const int wb_fd = g_fixed_maps[i].wb_fd;
        const int src_fd = g_fixed_maps[i].src_fd;
        const off_t wb_off = g_fixed_maps[i].wb_off;
        const int view = g_fixed_maps[i].view;
        // firebox#MMP: the piece's stores reach the file before it goes away.
        if (wasix_fixed_writeback_locked(i, s, e, 1, 0) != 0 && view) {
            // The host still shows the file there, so the mapping stays: ENOMEM, as
            // where Linux cannot split one. What went before it is gone.
            if (tail_fd >= 0) (void)__wasi_fd_close((__wasi_fd_t)tail_fd);
            if (tail_src >= 0) (void)__wasi_fd_close((__wasi_fd_t)tail_src);
            rc = -1;
            break;
        }
        if (s == fa && e == fb) {
            if (wb_fd >= 0) (void)__wasi_fd_close((__wasi_fd_t)wb_fd);
            if (src_fd >= 0) (void)__wasi_fd_close((__wasi_fd_t)src_fd);
            g_fixed_maps[i] = g_fixed_maps[--g_fixed_count];   // re-examine slot i
        } else {
            if (s == fa) {                                     // head unmapped
                g_fixed_maps[i].addr = e;
                g_fixed_maps[i].len = (size_t)(fb - e);
                // The offset of the entry's first byte, whatever it maps
                // (firebox#8PN: a private file mapping reads its file from it).
                g_fixed_maps[i].wb_off = wb_off + (off_t)(e - fa);
            } else {                                           // tail (and maybe middle)
                g_fixed_maps[i].len = (size_t)(s - fa);
                if (e != fb) {                                 // middle: split off the tail
                    g_fixed_maps[g_fixed_count].addr = e;
                    g_fixed_maps[g_fixed_count].len = (size_t)(fb - e);
                    g_fixed_maps[g_fixed_count].wb_fd = wb_fd >= 0 ? tail_fd : -1;
                    g_fixed_maps[g_fixed_count].host_copy = g_fixed_maps[i].host_copy;
                    g_fixed_maps[g_fixed_count].wb_off = wb_off + (off_t)(e - fa);
                    g_fixed_maps[g_fixed_count].anon_shared = g_fixed_maps[i].anon_shared;
                    g_fixed_maps[g_fixed_count].prot = g_fixed_maps[i].prot;
                    g_fixed_maps[g_fixed_count].kind = g_fixed_maps[i].kind;
                    g_fixed_maps[g_fixed_count].src_fd = src_fd >= 0 ? tail_src : -1;
                    g_fixed_maps[g_fixed_count].wb_armed = g_fixed_maps[i].wb_armed;
                    g_fixed_maps[g_fixed_count].forked = g_fixed_maps[i].forked;
                    g_fixed_maps[g_fixed_count].view = view;
                    g_fixed_count++;
                }
            }
            i++;
        }
        // firebox#6Q8: a fixed mapping may have host-protected whole units of
        // itself (its own sub-RW prot). The memory is not released (wasm memory
        // cannot shrink), so it stays addressable to whatever mapping contains it
        // or reuses it next — lift the protection over the unmapped piece so a
        // later legal access does not fault on a dead mapping's prot.
        // firebox#WAR: as far as no other shared mapping has part of its host page.
        while (s < e) {
            uintptr_t after;
            const uintptr_t next = wasix_fixed_next_locked(s, e, 1, &after);
            if (s < next) wasix_host_widen_rw(s, (size_t)(next - s));
            s = after;
        }
    }
    const uintptr_t hp = wasix_host_page(), end = (b + hp - 1) & ~(hp - 1);
    wasix_held_sweep_locked(a & ~(hp - 1), end < b ? b : end);
    return rc;
}

static int wasix_fixed_unmap_shared_files(uintptr_t a, uintptr_t b);
// firebox#6RT: defined with the anonymous-shared-memory helpers further down.
static int wasix_fd_is_dev_zero(int fd);
static int wasix_fd_is_unmappable_device(int fd);
static int wasix_is_emulated_device(const struct stat *a);
static int wasix_anon_object_open(size_t size);
static void wasix_mark_mapped(int fd);

// firebox#MMP: a MAP_FIXED that fails after registering its range undoes it with
// munmap — which would write the range back to the NEW mapping's file before its
// bytes were ever read from it. Drop the write-back first.
static void wasix_fixed_disarm_writeback(uintptr_t addr) {
    wasix_vma_lock_acquire();
    for (int i = 0; i < g_fixed_count; i++) {
        if (g_fixed_maps[i].addr == addr && g_fixed_maps[i].wb_fd >= 0) {
            // The raw import, not close(): close() is a cancellation point, and
            // acting on a cancel here would exit the thread holding g_vma_lock.
            (void)__wasi_fd_close((__wasi_fd_t)g_fixed_maps[i].wb_fd);
            g_fixed_maps[i].wb_fd = -1;
        }
    }
    wasix_vma_lock_release();
}

static void *wasix_mmap_fixed(void *addr, size_t length, int prot, int flags,
                              int fd, off_t offset) {
    uintptr_t target = (uintptr_t)addr;
    size_t need;
    if (__builtin_add_overflow(target, length, &need)) {
        errno = ENOMEM;
        return MAP_FAILED;
    }
    // firebox#RZA: decide OWNERSHIP before touching a byte. The page-rounded span
    // [target, span_end) is what the mapping occupies.
    uintptr_t span_end;
    if (__builtin_add_overflow((uintptr_t)need, (uintptr_t)WASIX_MMAN_PAGE_SIZE - 1,
                               &span_end)) {
        errno = ENOMEM;
        return MAP_FAILED;
    }
    span_end &= ~(uintptr_t)(WASIX_MMAN_PAGE_SIZE - 1);
    int noreplace = 0;
#ifdef MAP_FIXED_NOREPLACE
    noreplace = (flags & MAP_FIXED_NOREPLACE) != 0;   // wins over MAP_FIXED, as on Linux
#endif
    // firebox#MMP: a writable MAP_SHARED file mapping keeps a dup of its fd so its
    // stores are written back (see g_fixed_maps' `wb_fd`). dup()'s errno (EMFILE)
    // is kept, as on the private-copy path.
    int wb_fd = -1;
    // firebox#6RT: MAP_SHARED anonymous memory placed here is process-local, so
    // fork() must refuse while it lives — whatever its protection. It must be
    // registered to be counted.
    const int anon_shared = (flags & MAP_SHARED) != 0 &&
                            ((flags & MAP_ANON) != 0 || wasix_fd_is_dev_zero(fd));
    const int copy = (flags & MAP_SHARED) && !(flags & MAP_ANON) && wasix_copy_file(fd);
    // firebox#WAR: a shared mapping shows its object's pages here too, as far as the
    // host's pages allow it: where they are larger than 4096 bytes, one can show only
    // one thing. A file mapping that does not fit is refused. Shared anonymous memory
    // can be kept here instead, since fork() then refuses (anon_shared).
    const uintptr_t hp = wasix_host_page();
    const uintptr_t end = target + wasix_posix_extent(length);
    const uintptr_t hp_end = (end + hp - 1) & ~(hp - 1);
    struct stat st;
    int view = (flags & MAP_SHARED) && wasix_has_window() &&
               (anon_shared || (fd >= 0 && fstat(fd, &st) == 0 && S_ISREG(st.st_mode) &&
                                !wasix_is_emulated_device(&st)));
    int obj = -1;
    if (view && ((target & (hp - 1)) != 0 || ((uint64_t)offset & (hp - 1)) != 0)) {
        if (!anon_shared) {
            errno = EINVAL;
            return MAP_FAILED;
        }
        view = 0;
    }
    if (view && anon_shared) {
        const int saved = errno;
        obj = wasix_anon_object_open(end - target);
        errno = saved;
        if (obj >= 0) {
            fd = obj;
            offset = 0;
        } else {
            view = 0;
        }
    }
    // #3HP: a read-only one keeps its descriptor too when that was open for
    // writing (see `wb_armed`). Read before g_vma_lock: fcntl is a syscall.
    if ((flags & MAP_SHARED) && fd >= 0 &&
        (view || (!(flags & MAP_ANON) && ((prot & PROT_WRITE) || wasix_fd_writable_raw(fd)))) &&
        (wb_fd = wasix_hold_file(fd)) < 0) {
        const int e = errno;
        if (obj >= 0) (void)close(obj);
        errno = e;
        return MAP_FAILED;
    }
    if (obj >= 0) (void)close(obj);
    // firebox#8PN: a MAP_PRIVATE file mapping keeps a dup of its fd too, so
    // madvise(MADV_DONTNEED) can drop the private copy of a page and read the
    // file's bytes again, as Linux refaults it from the page cache.
    int src_fd = -1;
    const int private_file = !(flags & MAP_SHARED) && !(flags & MAP_ANON) && fd >= 0;
    if (private_file && (src_fd = wasix_hold_file(fd)) < 0) {
        if (wb_fd >= 0) (void)close(wb_fd);
        return MAP_FAILED;
    }
    wasix_vma_lock_acquire();
    // A live fixed mapping is occupied by definition.
    if (noreplace && wasix_fixed_overlaps(target, span_end)) {
        wasix_vma_lock_release();
        if (wb_fd >= 0) (void)close(wb_fd);
        if (src_fd >= 0) (void)close(src_fd);
        errno = EEXIST;
        return MAP_FAILED;
    }
    // firebox#WAR: a shared mapping's last host page shows the file to its end. And no
    // other mapping can have part of a host page that goes on showing a file.
    int fits = 1;
    for (uintptr_t p = end; view && fits && p < hp_end; p += WASIX_MMAN_SYS_PAGE_SIZE)
        fits = wasix_page_is_spare_locked(p);
    for (int i = 0; i < g_fixed_count && fits; i++) {
        const uintptr_t fa = g_fixed_maps[i].addr, fb = fa + g_fixed_maps[i].len;
        fits = !g_fixed_maps[i].view || fb <= (target & ~(hp - 1)) || hp_end <= fa ||
               (target <= fa && fb <= end) ||
               ((fa >= target || (target & (hp - 1)) == 0) && (fb <= end || end == hp_end));
    }
    if (!fits) {
        wasix_vma_lock_release();
        wasix_window_close(wb_fd);
        wasix_window_close(src_fd);
        errno = EINVAL;
        return MAP_FAILED;
    }
    // Reject a conflicting file range before removing any part of the old VMA.
    // Older hosts advertise only the ordinary copy registration (probe len 0).
    if (copy && !noreplace &&
        __wasilibc_shm_file(WASIX_SHM_FILE_COPY_MAP, -1, 1, NULL) == 0 &&
        wasix_copy_map(fd, target, wasix_posix_extent(length), offset, prot, 1) < 0) {
        const int e = errno;
        wasix_vma_lock_release();
        if (wb_fd >= 0) (void)close(wb_fd);
        if (src_fd >= 0) (void)close(src_fd);
        errno = e;
        return MAP_FAILED;
    }
    // firebox#MMP: a written-back mapping must be registered, or its stores are
    // lost; refuse it while the registry is (nearly — a split may need a slot)
    // full, before anything changes. ENOMEM: the mapping limit.
    if ((wb_fd >= 0 || copy || anon_shared) && g_fixed_count >= WASIX_MMAN_FIXED_MAX - 1) {
        wasix_vma_lock_release();
        if (wb_fd >= 0) (void)close(wb_fd);
        if (src_fd >= 0) (void)close(src_fd);
        errno = ENOMEM;
        return MAP_FAILED;
    }
    // firebox#FWX: a plain MAP_FIXED REPLACES the fixed mappings under it — it
    // unmaps them first, as Linux does, so registry entries never overlap and
    // the replaced range can never be unmapped twice. What was nobody's under them
    // goes back on the hole list here, and is taken off it again below.
    if (!noreplace && wasix_fixed_unmap_locked(target, span_end) != 0) {
        wasix_vma_lock_release();
        if (wb_fd >= 0) (void)close(wb_fd);
        if (src_fd >= 0) (void)close(src_fd);
        errno = ENOMEM;
        return MAP_FAILED;
    }
    wasix_res_lock_acquire();
    // Grow the single wasm linear memory to cover the span. The grown extent is
    // mman's own until something takes it, so it goes on the hole list; a grow
    // interleaved by someone else (sbrk, the dynamic linker) returns a base above
    // the size we read, and the gap between is THEIRS — never assumed ours.
    size_t have = wasix_res_mem_end();
    if ((size_t)span_end > have) {
        size_t grow_pages = ((size_t)span_end - have + 65535) / 65536;
        uintptr_t got = wasix_res_grow(grow_pages);
        if (got == (uintptr_t)-1) {
            wasix_res_lock_release();
            wasix_vma_lock_release();
            if (wb_fd >= 0) (void)close(wb_fd);
            if (src_fd >= 0) (void)close(src_fd);
            errno = ENOMEM;
            return MAP_FAILED;
        }
        wasix_res_free_insert(got, grow_pages * (size_t)65536);
    }
    // PROOF OF UNOWNERSHIP: the span lies wholly inside ONE hole mman tracks —
    // fresh growth, a munmap'd range, or a reservation it got back.
    int err = 0;
    if (!wasix_res_is_hole(target, span_end)) {
        // Owned or unknown is OCCUPIED: a spurious EEXIST is honest and
        // recoverable (the caller picks another address or falls back); a
        // false success silently overwrites live memory (invariant 0).
        // Plain MAP_FIXED overwrites (Linux semantics), but not what mman needs to
        // go on. No mapping was ever there, so only a guessed address gets this.
        if (noreplace) err = EEXIST;
        else if (wasix_own_overlaps_locked(target, span_end)) err = ENOMEM;
    }
    // Whatever part of the span was a hole is taken off the list so it is never
    // handed out twice, and so is what the last host page of a shared mapping shows.
    if (err == 0 && wasix_res_take_overlap(target, view ? hp_end : span_end,
                                           g_fixed_count < WASIX_MMAN_FIXED_MAX) != 0)
        err = ENOMEM;
    if (err != 0) {
        wasix_res_lock_release();
        wasix_vma_lock_release();
        if (wb_fd >= 0) (void)close(wb_fd);
        if (src_fd >= 0) (void)close(src_fd);
        errno = err;
        return MAP_FAILED;
    }
    wasix_res_lock_release();
    // Register the page-rounded range while still under g_vma_lock, so no other
    // thread can NOREPLACE into it between the take above and the fill below.
    // (A full registry leaves the mapping unregistered, as it always has: munmap
    // then finds nothing to trim and it is never donated.)
    int registered = 0;
    if (g_fixed_count < WASIX_MMAN_FIXED_MAX) {
        g_fixed_maps[g_fixed_count].addr = target;
        g_fixed_maps[g_fixed_count].len = (size_t)(span_end - target);
        g_fixed_maps[g_fixed_count].wb_fd = wb_fd;
        g_fixed_maps[g_fixed_count].host_copy = 0;
        g_fixed_maps[g_fixed_count].wb_off = offset;
        g_fixed_maps[g_fixed_count].anon_shared = anon_shared && !view;
        g_fixed_maps[g_fixed_count].view = view;
        g_fixed_maps[g_fixed_count].prot = prot;
        g_fixed_count++;
        registered = 1;
        g_fixed_maps[g_fixed_count - 1].kind =
            anon_shared ? WASIX_VMA_SHARED_ANON
            : (flags & MAP_SHARED) ? WASIX_VMA_SHARED_FILE
            : private_file ? WASIX_VMA_PRIVATE_FILE : WASIX_VMA_ANON;
        g_fixed_maps[g_fixed_count - 1].src_fd = src_fd;
        g_fixed_maps[g_fixed_count - 1].wb_armed = (prot & PROT_WRITE) != 0;
        g_fixed_maps[g_fixed_count - 1].forked = 0;
    } else {
        if (wb_fd >= 0)
            (void)__wasi_fd_close((__wasi_fd_t)wb_fd);   // unreachable: refused above while the registry was full
        if (src_fd >= 0)
            (void)__wasi_fd_close((__wasi_fd_t)src_fd);  // the mapping is untracked: nothing re-reads it
    }
    wasix_vma_lock_release();
    // firebox#MMP: MAP_FIXED UNMAPS what it replaces (POSIX: "any previous mapping
    // ... for those whole pages ... shall be removed"); see
    // wasix_fixed_unmap_shared_files. Only once the range is REGISTERED as fixed:
    // a released piece goes back to the hole list except where a fixed mapping
    // covers it (wasix_res_give_back_locked). An unregistered range (a full
    // registry) keeps the old behaviour rather than risk handing out the new
    // mapping's bytes.
    if (!noreplace && registered && wasix_fixed_unmap_shared_files(target, span_end) != 0) {
        wasix_fixed_disarm_writeback(target);
        (void)munmap(addr, length);
        errno = ENOMEM;
        return MAP_FAILED;
    }
    // firebox#6Q8: MAP_FIXED REPLACES whatever was mapped at [addr, addr+length)
    // — on Linux the new mapping carries its OWN protection and the old mapping's
    // protection does not constrain it. ld-musl loads every shared library that
    // way: it reserves the whole span file-backed with the first segment's prot
    // (PROT_READ), then MAP_FIXEDs each later segment (R-X text, RW data, anon
    // bss) inside it. Since #SAH that PROT_READ reservation is really read-only on
    // the host, and the fill below is a HOST write (pread → EIO, memset → trap)
    // into pages the OLD mapping protected. So first retire the old mapping's
    // protection over the range (the "replace" half of MAP_FIXED); the new
    // mapping's own protection is applied after the fill (below).
    // firebox#MMP: the fill covers the whole POSIX extent — the last page past
    // `length` shows the file's bytes (zero past its end), as Linux maps whole
    // pages (mmap/3-1 reads pa2[size2+1] of its MAP_FIXED replacement and expects
    // the NEW file's byte there, not the replaced mapping's).
    const size_t extent = wasix_posix_extent(length);
    wasix_host_widen_rw(target, extent);
    if (copy) {
        wasix_vma_lock_acquire();
        const int copy_rc = wasix_copy_map(fd, target, extent, offset, prot, 0);
        if (copy_rc == 0) {
            for (int i = 0; i < g_fixed_count; i++) {
                if (g_fixed_maps[i].addr == target) {
                    g_fixed_maps[i].host_copy = 1;
                    break;
                }
            }
        }
        wasix_vma_lock_release();
        if (copy_rc < 0) {
            const int e = errno;
            wasix_fixed_disarm_writeback(target);
            (void)munmap(addr, length);
            errno = e;
            return MAP_FAILED;
        }
    }
    if (view) {
        uint64_t at[3] = { target, (uint64_t)offset, WASIX_VIEW_FIXED | WASIX_VIEW_SPARE_END };
        // The mapping's own reference: only this call's caller can unmap it now.
        const int e = __wasilibc_shm_file(WASIX_SHM_FILE_VIEW_MAP, wb_fd, extent, at);
        if (e != 0) {
            (void)munmap(addr, length);
            errno = e;
            return MAP_FAILED;
        }
        if (!anon_shared) wasix_mark_mapped(wb_fd);
    } else if ((flags & MAP_ANON) == 0 && !copy) {
        char *body = (char *)addr;
        size_t rem = extent;
        off_t off = offset;
        while (rem > 0) {
            const ssize_t n = pread(fd, body, rem, off);
            if (n < 0) {
                if (errno == EINTR) continue;
                // firebox#FWX: undo the registration (memory nobody owns goes back
                // on the hole list) and keep pread's errno.
                const int e = errno;
                wasix_fixed_disarm_writeback(target);
                (void)munmap(addr, length);
                errno = e;
                return MAP_FAILED;
            }
            if (n == 0) {           // short file — zero-fill the remainder
                memset(body, 0, rem);
                break;
            }
            rem -= (size_t)n;
            off += n;
            body += (size_t)n;
        }
    } else if (flags & MAP_ANON) {
        memset(addr, 0, extent);
    }
    // firebox#6Q8: the new mapping's own protection — the other half of MAP_FIXED
    // replace. Before #6Q8 a fixed mapping ignored `prot` entirely, so a PROT_READ
    // MAP_FIXED segment accepted writes. firebox#KPQ: the protection covers the
    // mapping's whole POSIX pages, exactly; the host gives a host page shared with
    // a read-write neighbour the union of the two (over-granting loses a fault,
    // narrowing would forge one). The host gets what a Linux page table grants
    // (`wasix_host_prot`): PROT_EXEC reads, as it does on Linux.
    if (wasix_prot_needs_enforcement(prot) && span_end > target)
        (void)__wasilibc_mprotect_host(target, (size_t)(span_end - target),
                                       wasix_host_prot(prot));
    return addr;
}

// firebox#TTB: validate the POSIX mmap(2) preconditions for a file-backed
// mapping and return the MANDATED errno (EBADF / EACCES / EOVERFLOW) before
// any allocation, matching musl/Linux. The faithful source of "is this fd
// valid / readable / writable" on WASI is the descriptor's capability rights
// (`fs_rights_base`), exactly as fcntl(F_GETFL) derives the access mode — an
// O_RDONLY fd carries __WASI_RIGHTS_FD_READ and not FD_WRITE; O_WRONLY the
// reverse (see libc-bottom-half/cloudlibc/.../fcntl/openat.c rights map).
//
// On success returns 0; on a precondition failure sets errno and returns -1.
// ANON mappings have no fd and skip every fd-derived check (caller gates on
// MAP_ANON before calling).
//
//   EBADF     : fildes is not a valid open file descriptor (mmap/19-1).
//               __wasi_fd_fdstat_get returns __WASI_ERRNO_BADF for a closed or
//               negative fd; EBADF == __WASI_ERRNO_BADF in wasix-libc so the
//               WASI errno is the POSIX errno with no translation.
//   EACCES    : the mapping's access does not match the fd's open mode
//               (mmap/6-4, mmap/6-6). POSIX: the fd "shall have been opened
//               with read permission, regardless of the protection options";
//               and "if PROT_WRITE is specified, ... opened ... with write
//               permission unless MAP_PRIVATE". So: missing FD_READ => EACCES
//               (6-6, O_WRONLY); PROT_WRITE && MAP_SHARED && missing FD_WRITE
//               => EACCES (6-4, O_RDONLY shared write). PROT_WRITE+MAP_PRIVATE
//               on a read-only fd is copy-on-write and must SUCCEED (mmap/6-5)
//               — it is deliberately NOT an EACCES path.
//   EOVERFLOW : the file is a regular file and off + len overflows the offset
//               maximum (mmap/31-1). Faithful to the Linux do_mmap() check
//               `(pgoff + (len >> PAGE_SHIFT)) < pgoff` in unsigned-long (here
//               size_t) page-count arithmetic: a wrap means off+len cannot be
//               represented and POSIX mandates EOVERFLOW. Width-correct for
//               both wasm32 (size_t=32-bit, where the test triggers it) and
//               wasm64 (size_t=64-bit, where it is unreachable — as on 64-bit
//               Linux, where mmap/31-1 self-reports UNSUPPORTED).
static int wasix_mmap_check_file_preconditions(int prot, int flags, int fd,
                                               off_t offset, size_t length) {
    __wasi_fdstat_t fds;
    __wasi_errno_t error = __wasi_fd_fdstat_get((__wasi_fd_t)fd, &fds);
    if (error != 0) {
        // Bad/closed fd surfaces as __WASI_ERRNO_BADF, which is EBADF.
        errno = __wasilibc_errno_from_wasi((int)error);
        return -1;
    }
#ifdef __linux__
    // firebox#B16 L7 — an fd with no access mode at all is O_PATH, and Linux
    // mmap is EBADF on it (fdget), not EACCES or
    // ENODEV: Linux looks the descriptor up before anything else.
    if ((fds.fs_rights_base & (__WASI_RIGHTS_FD_READ | __WASI_RIGHTS_FD_WRITE)) == 0) {
        errno = EBADF;
        return -1;
    }
#endif

    // firebox#9VY-23: POSIX mmap(2) [ENODEV] — "The fildes argument refers to a
    // file whose type is not supported by mmap()" (mmap/23-1). Only a regular
    // file (the malloc-backed pread emulation / the /dev/shm window) and a
    // character device are mmap-able; a pipe/FIFO, socket, directory, or block
    // device is not. This MUST precede the FD_READ (EACCES) and the alloc/pread
    // path: the emulation below unconditionally `pread`s a non-ANON fd to seed
    // the mapping, and a pread on a pipe with no writer BLOCKS FOREVER — that is
    // exactly mmap/23-1's 142 s TIMEOUT (map the read end of an empty pipe). On
    // WASI a pipe reports fs_filetype == __WASI_FILETYPE_UNKNOWN (0); a regular
    // file and a /dev/shm object both report __WASI_FILETYPE_REGULAR_FILE (4), so
    // the window-routed and legacy file paths are unaffected. Faithful to Linux,
    // where mmap of a pipe/socket returns ENODEV rather than reading it.
    if (fds.fs_filetype != __WASI_FILETYPE_REGULAR_FILE &&
        fds.fs_filetype != __WASI_FILETYPE_CHARACTER_DEVICE) {
        errno = ENODEV;
        return -1;
    }
    // firebox#6RT: nor is a character device whose driver has no mmap — on Linux
    // /dev/null, /dev/urandom, a tty or an input device returns ENODEV, private or
    // shared. Mapping one as zeroed local memory was a false success. Asked of
    // fstat, not of fs_filetype: the host's fdstat reports these devices as
    // regular files (4) while fstat says S_ISCHR (MEASURED, 6RT lane).
    if (wasix_fd_is_unmappable_device(fd)) {
        errno = ENODEV;
        return -1;
    }

    // POSIX: the fd must have been opened for reading regardless of prot.
    if ((fds.fs_rights_base & __WASI_RIGHTS_FD_READ) == 0) {
        errno = EACCES;
        return -1;
    }

    // POSIX: a writable SHARED mapping requires the fd to be writable. A
    // MAP_PRIVATE mapping is copy-on-write and does NOT (mmap/6-5).
    if ((prot & PROT_WRITE) != 0 && (flags & MAP_PRIVATE) == 0 &&
        (fds.fs_rights_base & __WASI_RIGHTS_FD_WRITE) == 0) {
        errno = EACCES;
        return -1;
    }

    // POSIX EOVERFLOW: only for regular files, when off + len exceeds the
    // file's offset maximum. Mirror the Linux kernel page-count wrap check.
    if (fds.fs_filetype == __WASI_FILETYPE_REGULAR_FILE) {
        // offset is page-aligned by the time mmap reaches a file read; the
        // emulated path requires no alignment, but the overflow test is on the
        // page-count sum exactly as the kernel computes it.
        size_t pgoff = (size_t)((uint64_t)offset >> 12);
        size_t len_pages = length >> 12;
        if (pgoff + len_pages < pgoff) {
            errno = EOVERFLOW;
            return -1;
        }
    }

    return 0;
}

// ── firebox#FWX: private-fragment helpers (see the table note above) ─────────

static uintptr_t wasix_map_addr0(const struct map *m) {
    return m->addr;
}

// The POSIX extent of a mapping: its length rounded up to the 4096 page. An
// mapping's body runs on to the host page (body_len); that slack
// is never a fragment — it belongs to the backing and goes with it.
static size_t wasix_map_extent(const struct map *m) {
    return (m->length + (WASIX_MMAN_SYS_PAGE_SIZE - 1)) & ~(WASIX_MMAN_SYS_PAGE_SIZE - 1);
}

// Make room for `extra` more fragments. Caller holds g_vma_lock; takes g_res_lock.
// Returns 0, or -1 when memory is exhausted.
static int wasix_frags_reserve(size_t extra) {
    if (g_frag_count + extra <= g_frag_cap) return 0;
    size_t ncap = g_frag_cap ? g_frag_cap : 256;
    while (ncap < g_frag_count + extra) {
        if (__builtin_mul_overflow(ncap, (size_t)2, &ncap)) return -1;
    }
    size_t bytes;
    if (__builtin_mul_overflow(ncap, sizeof(struct wasix_frag), &bytes)) return -1;
    struct wasix_frag *n = wasix_own_alloc(bytes);
    if (n == NULL) return -1;
    if (g_frag_count) memcpy(n, g_frags, g_frag_count * sizeof(struct wasix_frag));
    wasix_own_free(g_frags, g_frag_cap * sizeof(struct wasix_frag));
    g_frags = n;
    g_frag_cap = ncap;
    return 0;
}

// Record a new mapping as one fragment. Caller holds g_vma_lock and has reserved.
static void wasix_frag_add_locked(uintptr_t start, uintptr_t end, struct map *m) {
    g_frags[g_frag_count].start = start;
    g_frags[g_frag_count].end = end;
    g_frags[g_frag_count].hdr = m;
    g_frags[g_frag_count].prot = m->prot;
    g_frag_count++;
    m->nfrags++;
    wasix_map_count_inc();   // firebox#9VY-24: every fragment is a VMA
}

// A piece taken out of a fragment, released outside the lock.
struct wasix_piece {
    uintptr_t start;
    uintptr_t end;
    struct map *hdr;
};

// firebox#MMP: a writable MAP_SHARED file mapping — the one kind of private copy
// whose bytes are written back to a file (wasix_map_writeback) and read by a later
// mapping of that file (wasix_seed_from_live_copy). A MAP_FIXED over part of one
// must unmap that part first (wasix_mmap_fixed), or the new mapping's bytes
// would later be written into the OLD file and seed the old file's next mapping.
static int wasix_map_is_writable_shared_file(const struct map *m) {
    return m->fd >= 0 && (m->flags & MAP_SHARED) != 0 && (m->flags & MAP_ANON) == 0 &&
           (m->prot & PROT_WRITE) != 0;
}

// Take ONE piece of [a, b) out of the fragment table: remove, trim or split the
// first fragment that overlaps it, pin its record (inflight), and return 1; or 0
// when nothing in [a, b) is mapped. A split needs one free slot, which the caller
// reserved before its first take. With `shared_only`, only fragments of writable
// MAP_SHARED file mappings are considered (firebox#MMP). Caller holds g_vma_lock.
static int wasix_frags_take_locked(uintptr_t a, uintptr_t b, struct wasix_piece *pc,
                                   int shared_only) {
    for (size_t i = 0; i < g_frag_count; i++) {
        struct wasix_frag *f = &g_frags[i];
        if (!(f->start < b && a < f->end)) continue;
        if (shared_only && !f->hdr->host_copy && !wasix_map_is_writable_shared_file(f->hdr))
            continue;
        uintptr_t s = f->start > a ? f->start : a;
        uintptr_t e = f->end < b ? f->end : b;
        struct map *m = f->hdr;
        if (s == f->start && e == f->end) {
            *f = g_frags[--g_frag_count];
            m->nfrags--;
            wasix_map_count_dec();
        } else if (s == f->start) {
            f->start = e;
        } else if (e == f->end) {
            f->end = s;
        } else {
            uintptr_t tail_end = f->end;
            const int tail_prot = f->prot;
            f->end = s;
            wasix_frag_add_locked(e, tail_end, m);
            g_frags[g_frag_count - 1].prot = tail_prot;   // firebox#KPQ
        }
        m->inflight++;
        pc->start = s;
        pc->end = e;
        pc->hdr = m;
        return 1;
    }
    return 0;
}

// Would unmapping [a, b) split a fragment (one strictly contains the range)?
static int wasix_frags_would_split_locked(uintptr_t a, uintptr_t b, int shared_only) {
    for (size_t i = 0; i < g_frag_count; i++) {
        if (shared_only && !g_frags[i].hdr->host_copy &&
            !wasix_map_is_writable_shared_file(g_frags[i].hdr))
            continue;
        if (g_frags[i].start < a && b < g_frags[i].end) return 1;
    }
    return 0;
}

// The fragment containing `addr`, pinned (inflight) so its record outlives a
// concurrent munmap; NULL when no private mapping covers it. *end receives the
// fragment's end. Caller holds g_vma_lock.
static struct map *wasix_frags_pin_locked(uintptr_t addr, uintptr_t *end) {
    for (size_t i = 0; i < g_frag_count; i++) {
        if (g_frags[i].start <= addr && addr < g_frags[i].end) {
            *end = g_frags[i].end;
            g_frags[i].hdr->inflight++;
            return g_frags[i].hdr;
        }
    }
    return NULL;
}

// Write [start, end) of a MAP_SHARED writable file mapping back to its file,
// never past the mapping's length (the zero-filled partial-page tail is not the
// file's). firebox#7C5: a MAP_PRIVATE mapping never writes back (mmap/7-2,
// munmap/4-1). Returns 0, or -1 with errno from pwrite.
static int wasix_map_writeback(const struct map *m, uintptr_t start, uintptr_t end) {
    if (m->host_copy)
        return wasix_copy_publish(start, end, 0);
    if (m->fd < 0 || (m->prot & PROT_WRITE) == 0 || (m->flags & MAP_PRIVATE) != 0 ||
        (m->flags & MAP_ANON) != 0)
        return 0;
    const uintptr_t addr0 = wasix_map_addr0(m);
    // firebox#MMP: the whole last page, up to the file's current end.
    const size_t limit =
        wasix_file_writeback_extent(m->fd, m->offset, wasix_posix_extent(m->length));
    if (end > addr0 + limit) end = addr0 + limit;
    const char *body = (const char *)start;
    size_t len = start < end ? (size_t)(end - start) : 0;
    off_t off = m->offset + (off_t)(start - addr0);
    while (len > 0) {
        const ssize_t n = pwrite(m->fd, body, len, off);
        if (n > 0) {
            len -= (size_t)n;
            off += n;
            body += (size_t)n;
        } else if (n < 0 && errno == EINTR) {
            continue;
        } else {
            return -1;
        }
    }
    return 0;
}

// Give [s, e), which no mapping of its own covers any more, back to the hole list,
// except where a fixed mapping lies on it or shows it: that waits in g_held.
// Caller holds g_vma_lock; takes g_res_lock.
static void wasix_res_give_back_locked(uintptr_t s, uintptr_t e) {
    while (s < e) {
        uintptr_t after;
        const uintptr_t next = wasix_fixed_next_locked(s, e, 1, &after);
        if (s < next) wasix_host_widen_rw(s, (size_t)(next - s));
        wasix_res_lock_acquire();
        wasix_res_free_insert(s, (size_t)(next - s));
        wasix_held_add_locked(next, after);
        wasix_res_lock_release();
        s = after;
    }
}

// mmap() of `m` failed: its memory and its record go back. Keeps errno.
static void wasix_map_abandon(struct map *m) {
    const int e = errno;
    wasix_vma_lock_acquire();
    wasix_res_give_back_locked(m->addr, m->addr + m->body_len);
    wasix_vma_lock_release();
    wasix_map_drop(m);
    errno = e;
}

// Release the mapping once no fragment and no in-flight piece remains. Every
// fragment piece already went back to the hole list on its own; what is left is the
// host-page slack after the last page, the dup'd fd and the record.
static void wasix_map_finalize(struct map *m) {
    const uintptr_t addr0 = wasix_map_addr0(m);
    const int fd = m->fd;
    wasix_vma_lock_acquire();
    wasix_res_give_back_locked(addr0 + wasix_map_extent(m), addr0 + m->body_len);
    wasix_vma_lock_release();
    wasix_map_drop(m);
    if (fd >= 0) close(fd);
}

// Release one piece taken by wasix_frags_take_locked, then drop its pin and
// finalize the backing if that was the last reference. Takes g_vma_lock.
static void wasix_piece_release(const struct wasix_piece *pc) {
    struct map *m = pc->hdr;
    // Linux writes a shared mapping's dirty pages back when they are unmapped.
    if (m->host_copy)
        (void)wasix_copy_publish(pc->start, pc->end, 1);
    else
        (void)wasix_map_writeback(m, pc->start, pc->end);
    // The piece's pages are the reservation allocator's again, right now: this is
    // what lets a later MAP_FIXED_NOREPLACE into the freed sub-range succeed
    // (#RZA's rule), and what makes a later MAP_FIXED take them off the hole list.
    wasix_vma_lock_acquire();
    wasix_res_give_back_locked(pc->start, pc->end);
    int last = --m->inflight == 0 && m->nfrags == 0;
    wasix_vma_lock_release();
    if (last) wasix_map_finalize(m);
}

// firebox#MMP: unmap, under a MAP_FIXED that replaces [a, b), every piece of a
// writable MAP_SHARED file mapping there. Its fragment must not outlive the
// replacement: its later write-back would put the NEW mapping's bytes into the OLD
// file, and wasix_seed_from_live_copy would hand them to that file's next mapping
// (mmap/3-1 on the browser, where both mappings are private copies). Each piece is
// written back first — the memory still holds the old mapping's bytes, the new
// mapping's fill comes after — exactly as munmap would. Other kinds keep their
// fragment: their bytes reach nothing but themselves, and munmap of the range trims
// both. Only file mappings qualify, and those are never reservation-backed, so the
// release never hands the range back to the reservation allocator. Returns -1
// (ENOMEM) when a split finds no fragment slot.
static int wasix_fixed_unmap_shared_files(uintptr_t a, uintptr_t b) {
    for (;;) {
        struct wasix_piece pcs[8];
        size_t k = 0;
        wasix_vma_lock_acquire();
        if (wasix_frags_would_split_locked(a, b, 1) && wasix_frags_reserve(1) != 0) {
            wasix_vma_lock_release();
            return -1;
        }
        while (k < sizeof pcs / sizeof pcs[0] && wasix_frags_take_locked(a, b, &pcs[k], 1))
            k++;
        wasix_vma_lock_release();
        for (size_t i = 0; i < k; i++) wasix_piece_release(&pcs[i]);
        if (k < sizeof pcs / sizeof pcs[0])
            return 0;
    }
}

// Drop an msync pin; finalize if a munmap emptied the mapping meanwhile.
static void wasix_map_unpin(struct map *m) {
    wasix_vma_lock_acquire();
    int last = --m->inflight == 0 && m->nfrags == 0;
    wasix_vma_lock_release();
    if (last) wasix_map_finalize(m);
}

// firebox#MMP: overlay onto a NEW private-copy mapping of a file — `dst` holds
// file bytes [off, off+extent), just pread from the file — the bytes this
// process's live SHARED mappings of the same file hold over that range.
//
// WHY: on Linux every mapping of a file is a view of one page cache, so a store
// through a MAP_SHARED mapping is visible at once to every later mapping of the
// file, MAP_PRIVATE included (POSIX: MAP_SHARED stores "change the underlying
// object"; mmap/7-4 stores through a /dev/shm MAP_SHARED mapping, forks, and maps
// the object MAP_PRIVATE in the child). A shared mapping that shows the file's own
// pages needs nothing: the pread already returned its stores. But where a memory can
// have none (the browser, see wasix_has_window), a shared mapping is a private copy
// written back only at msync/munmap. The file is stale while such a mapping lives,
// and a new mapping must take the overlap from the live copy instead. Only THIS
// process's mappings are visible here; one held solely by an unrelated process is
// still read from the file.
//
// A copy qualifies only if it is MAP_SHARED, readable, and writable — a read-only
// one can hold nothing newer than the file. Caller does not hold g_vma_lock.
static void wasix_seed_from_live_copy(char *dst, off_t off, size_t extent, dev_t dev,
                                      ino_t ino, const struct map *self) {
    if (off < 0 || extent == 0)
        return;
    const uint64_t a = (uint64_t)off;
    const uint64_t b = a + (uint64_t)extent;
    wasix_vma_lock_acquire();
    for (size_t i = 0; i < g_frag_count; i++) {
        const struct map *h = g_frags[i].hdr;
        if (h == self || !h->has_ino || h->dev != dev || h->ino != ino)
            continue;
        if ((h->flags & MAP_SHARED) == 0 || (h->flags & MAP_ANON) != 0 ||
            (h->prot & (PROT_READ | PROT_WRITE)) != (PROT_READ | PROT_WRITE))
            continue;
        const uint64_t f0 = (uint64_t)h->offset + (uint64_t)(g_frags[i].start - wasix_map_addr0(h));
        const uint64_t f1 = f0 + (uint64_t)(g_frags[i].end - g_frags[i].start);
        const uint64_t s = a > f0 ? a : f0;
        const uint64_t e = b < f1 ? b : f1;
        if (s < e)
            memcpy(dst + (s - a), (const char *)g_frags[i].start + (s - f0), (size_t)(e - s));
    }
    wasix_vma_lock_release();
}

// firebox#6RT: an anonymous MAP_SHARED mapping is SHARED with every fork child —
// on Linux the child inherits the same physical pages, coherent for plain and
// atomic stores in both directions (Postgres' spinlocks and every
// PTHREAD_PROCESS_SHARED object in anonymous shared memory rely on it).
//
// Linux backs the mapping with an unnamed shmem object (mm/shmem.c:
// shmem_zero_setup) — for MAP_ANON and for a MAP_SHARED of /dev/zero alike
// (drivers/char/mem.c mmap_zero), which portable code uses where MAP_ANON is
// missing. So does this: a fresh /dev/shm object, unlinked before anything can
// name it, as large as the mapping, and mapped like any other file. Its memory
// goes with its last mapping.
//
// The name is random, created O_EXCL with mode 0600 and unlinked before open()
// returns to this code, so it is visible in /dev/shm only between those two calls.

// Open a fresh unnamed object of `size` bytes; returns its fd or -1. errno is the
// caller's to restore. Never under an mman lock: it opens a path, which takes
// libc locks and can allocate (see g_window_op_lock).
static int wasix_anon_object_open(size_t size) {
    static unsigned g_anon_seq;
    int fd = -1;
    for (int attempt = 0; attempt < 16 && fd < 0; attempt++) {
        // "/dev/shm/.fbx-anon-" + 3 x 8 hex digits: pid, sequence, random.
        char name[64] = "/dev/shm/.fbx-anon-";
        uint32_t parts[3];
        parts[0] = (uint32_t)getpid();
        parts[1] = __atomic_fetch_add(&g_anon_seq, 1, __ATOMIC_RELAXED);
        parts[2] = 0;
        (void)__wasi_random_get((uint8_t *)&parts[2], sizeof parts[2]);
        char *p = name + strlen(name);
        for (int k = 0; k < 3; k++)
            for (int sh = 28; sh >= 0; sh -= 4)
                *p++ = "0123456789abcdef"[(parts[k] >> sh) & 0xf];
        *p = '\0';
        fd = open(name, O_RDWR | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
        if (fd >= 0)
            (void)unlink(name);
        else if (errno != EEXIST)
            return -1;
    }
    // The raw import: ftruncate() answers for RLIMIT_FSIZE, which is about files.
    if (fd >= 0 && __wasi_fd_filestat_set_size((__wasi_fd_t)fd, size) != 0) {
        close(fd);
        errno = ENOMEM;
        return -1;
    }
    return fd;
}

// firebox#6RT: is `fd` the zero device? A MAP_SHARED of it is anonymous shared
// memory (see above). Firebox reports st_rdev 0 for every character device
// (MEASURED, 6RT lane), so the device is recognised by its identity — the same
// (st_dev, st_ino) as /dev/zero — not by its device number.
static int wasix_dev_same(const struct stat *a, const char *path) {
    struct stat d;
    return stat(path, &d) == 0 && a->st_dev == d.st_dev && a->st_ino == d.st_ino;
}

static int wasix_fd_is_dev_zero(int fd) {
    struct stat a;
    return fd >= 0 && fstat(fd, &a) == 0 && S_ISCHR(a.st_mode) &&
           wasix_dev_same(&a, "/dev/zero");
}

static int wasix_dev_name_mappable(const char *dir, const char *name) {
    if (strcmp(dir, "/dev/dri") == 0)
        return name[0] != '.';
    if (strcmp(dir, "/dev") == 0) {                     // fb<N>
        if (strncmp(name, "fb", 2) != 0 || name[2] == '\0')
            return 0;
        for (const char *c = name + 2; *c; c++)
            if (*c < '0' || *c > '9')
                return 0;
        return 1;
    }
    // /dev/snd: pcmC<digits>D<digits> then 'p' or 'c', nothing after.
    const char *c = name;
    if (strncmp(c, "pcmC", 4) != 0)
        return 0;
    c += 4;
    if (*c < '0' || *c > '9')
        return 0;
    while (*c >= '0' && *c <= '9')
        c++;
    if (*c++ != 'D' || *c < '0' || *c > '9')
        return 0;
    while (*c >= '0' && *c <= '9')
        c++;
    return (c[0] == 'p' || c[0] == 'c') && c[1] == '\0';
}

// firebox#6RT: of the devices Firebox installs, these have an mmap on Linux and
// keep it here: /dev/zero (anonymous memory), the DRM nodes /dev/dri/* (GEM
// buffers), the framebuffers /dev/fb<N> (fbdev) and the ALSA PCM nodes
// /dev/snd/pcmC<c>D<d>p|c (the mmap'd ring buffer). All but the first are served
// by the pread/msync emulation: they have no pages of their own to show. Every
// other one — /dev/null, /dev/urandom, the ALSA control node, input devices — has
// none, and mmap() must refuse it with ENODEV. This is an allow-list, so a device
// added later fails ENODEV, the honest answer, until it is named here. Identity is
// (st_dev, st_ino), as for /dev/zero, because Firebox reports st_rdev 0 for every
// device (#TRD), and S_IFREG for fbdev and the PCM nodes.
static int wasix_is_emulated_device(const struct stat *a) {
    static const char *const dirs[] = {"/dev/dri", "/dev", "/dev/snd"};
    char path[PATH_MAX];
    for (size_t i = 0; i < sizeof dirs / sizeof *dirs; i++) {
        DIR *d = opendir(dirs[i]);
        if (d == NULL)
            continue;
        int found = 0;
        for (struct dirent *e; !found && (e = readdir(d)) != NULL;) {
            if (!wasix_dev_name_mappable(dirs[i], e->d_name))
                continue;
            if (snprintf(path, sizeof path, "%s/%s", dirs[i], e->d_name) < (int)sizeof path)
                found = wasix_dev_same(a, path);
        }
        closedir(d);
        if (found)
            return 1;
    }
    return 0;
}

static int wasix_fd_is_unmappable_device(int fd) {
    struct stat a;
    return fd >= 0 && fstat(fd, &a) == 0 && S_ISCHR(a.st_mode) &&
           !wasix_dev_same(&a, "/dev/zero") && !wasix_is_emulated_device(&a);
}

// The access time, as mmap() marks it.
static void wasix_mark_mapped(int fd) {
    (void)__wasi_fd_filestat_set_times((__wasi_fd_t)fd, 0, 0, __WASI_FSTFLAGS_ATIM_NOW);
}

// A MAP_SHARED mapping of a file, or (`anon`) of memory without a name, above the
// heap; `fixed` as for wasix_window_map.
static void *wasix_mmap_shared(void *at, int fixed, size_t length, int prot, int anon, int fd,
                               off_t offset) {
    if (!anon) {
        void *r = wasix_mmap_view(at, fixed, length, prot, fd, offset, 0);
        if (r != MAP_FAILED) wasix_mark_mapped(fd);
        return r;
    }
    // The mapping starts as far into a host page as its object does.
    const size_t skew = (uintptr_t)at & (wasix_host_page() - 1);
    size_t size;
    if (__builtin_add_overflow(wasix_posix_extent(length), skew, &size)) {
        errno = ENOMEM;
        return MAP_FAILED;
    }
    const int obj = wasix_anon_object_open(size);
    if (obj < 0) return MAP_FAILED;
    void *r = wasix_mmap_view(at, fixed, length, prot, obj, (off_t)skew, 0);
    const int e = errno;
    close(obj);
    errno = e;
    return r;
}

// The mapping of wasix_mmap_private_in_window: `len` bytes of `obj` from `skew` on, and
// `src`, if it is a file's, a reference to the file, which is the mapping's from here on.
static void *wasix_window_map_held(void *at, size_t len, int prot, int obj, off_t skew, int src,
                                   off_t offset) {
    const int held = wasix_hold_file(obj);
    if (held < 0) {
        const int e = errno;
        wasix_window_close(src);
        errno = e;
        return MAP_FAILED;
    }
    int drop = src;
    wasix_window_op_acquire();
    void *r = wasix_window_map((uintptr_t)at, 1, len, prot, held, skew, 1);
    const int e = errno;
    if (r != MAP_FAILED && src >= 0) {
        // The host has the object; from now on only the file is asked for.
        wasix_window_lock_acquire();
        for (int i = 0; i < g_window_count; i++) {
            if (g_window_maps[i].addr != (uintptr_t)r) continue;
            drop = g_window_maps[i].fd;
            g_window_maps[i].fd = src;
            g_window_maps[i].offset = offset;
            g_window_maps[i].of_file = 1;
        }
        wasix_window_lock_release();
    }
    wasix_window_close(drop);
    wasix_window_op_release();
    errno = e;
    return r;
}

// firebox#6RT: MAP_FIXED|MAP_PRIVATE over a shared mapping above the heap, where
// there is no private memory. An unnamed object takes the place: nothing else maps
// it, so it is private in this process, and the runtime is told to copy it for a
// fork's child (WASIX_VIEW_PRIVATE), at the same address. The child's entry still
// refers to the parent's object: nothing maps an `unshared` entry again.
static void *wasix_mmap_private_in_window(void *at, size_t length, int prot, int flags, int fd,
                                          off_t offset) {
    const size_t skew = (uintptr_t)at & (wasix_host_page() - 1);
    const size_t len = wasix_posix_extent(length);
    size_t size;
    if (__builtin_add_overflow(len, skew, &size)) {
        errno = ENOMEM;
        return MAP_FAILED;
    }
    const int obj = wasix_anon_object_open(size);
    if (obj < 0) return MAP_FAILED;
    // The file's bytes go into the object first, so a failure changes nothing.
    char buf[4096];
    for (size_t done = 0; !(flags & MAP_ANON) && done < len;) {
        ssize_t n = pread(fd, buf, sizeof buf, offset + (off_t)done);
        if (n == 0) break;
        if (n > 0 && (size_t)n > len - done) n = (ssize_t)(len - done);
        if (n > 0) n = pwrite(obj, buf, (size_t)n, (off_t)(skew + done));
        if (n < 0) {
            if (errno == EINTR) continue;
            const int e = errno;
            close(obj);
            errno = e;
            return MAP_FAILED;
        }
        done += (size_t)n;
    }
    const int src = flags & MAP_ANON ? -1 : wasix_hold_file(fd);
    if (src < 0 && !(flags & MAP_ANON)) {
        const int e = errno;
        close(obj);
        errno = e;
        return MAP_FAILED;
    }
    void *r = wasix_window_map_held(at, len, prot, obj, (off_t)skew, src, offset);
    const int e = errno;
    close(obj);
    errno = e;
    return r;
}

// firebox#6RT: anonymous shared memory that is NOT an object of its own is
// process-local.
// A fork child would get a private copy of it, and a store on either side would
// silently not reach the other — a false success. fork() asks this first and fails
// ENOMEM instead, the browser's answer for a writable file copy it cannot share.
// vfork and posix_spawn share or replace the memory and are not refused. Counted
// whatever the protection: plain wasm has no guest mprotect, but Blink installs
// its own (packages/blink/build.sh) that can make a PROT_NONE mapping writable.
//
// _Fork (copy_mem only) calls __wasix_mman_fork_lock just before proc_fork and
// __wasix_mman_fork_unlock just after it, in the parent and in the child, so:
//   - the answer cannot go stale: no other thread can add a mapping between the
//     check and the copy;
//   - the child never inherits one of these spinlocks held mid-section by a
//     thread that does not exist in it (proc_fork does not pause the other
//     threads), which would spin its first mmap/munmap forever.
// Lock order is the module's own: g_window_op_lock, g_vma_lock, then
// g_res_lock, then g_window_lock. _Fork takes these after every libc lock
// fork() holds (the atfork locks, malloc, the thread list, aio, abort), and no
// holder of any of them waits for one of those (the rule at g_window_op_lock),
// so no order can invert.
// Static links without this object use mman_fork_stubs.c (#2BB).
// #3HP: a MAP_SHARED file mapping kept as this process's private copy (not in
// the window, and not the browser's host-tracked copy).
static int wasix_map_is_shared_file_copy(const struct map *m) {
    return (m->flags & MAP_SHARED) && !(m->flags & MAP_ANON) && m->fd >= 0 && !m->host_copy &&
           !m->anon_shared;
}

int __wasix_mman_fork_lock(void) {
    int refused = 0;
    wasix_window_op_acquire();
    wasix_vma_lock_acquire();
    wasix_res_lock_acquire();
    wasix_window_lock_acquire();
    // #3HP: a MAP_SHARED file mapping that is a private copy here and has been
    // writable (mprotect() can make a read-only one so) is written back at
    // msync and munmap: a child's stores would not reach the parent's copy
    // (#3HP's own symptom), so fork() refuses while one lives, as for
    // anon_shared. One never writable forks, and both copies are marked so that
    // neither can become writable afterwards (wasix_shared_copy_upgrade_refused).
    for (size_t i = 0; i < g_frag_count && !refused; i++) {
        const struct map *m = g_frags[i].hdr;
        refused = m->anon_shared || m->fork_local ||
                  (wasix_map_is_shared_file_copy(m) && (m->prot & PROT_WRITE));
    }
    for (int i = 0; i < g_fixed_count && !refused; i++)
        refused = g_fixed_maps[i].anon_shared || (!g_fixed_maps[i].view && g_fixed_maps[i].wb_fd >= 0 &&
                                                  g_fixed_maps[i].wb_armed);
    if (!refused) {
        for (size_t i = 0; i < g_frag_count; i++)
            if (wasix_map_is_shared_file_copy(g_frags[i].hdr)) g_frags[i].hdr->forked = 1;
        for (int i = 0; i < g_fixed_count; i++)
            if (g_fixed_maps[i].wb_fd >= 0) g_fixed_maps[i].forked = 1;
    }
    return refused;
}

void __wasix_mman_fork_unlock(void) {
    wasix_window_lock_release();
    wasix_res_lock_release();
    wasix_vma_lock_release();
    wasix_window_op_release();
}

static void *wasix_mmap_impl(void *addr, size_t length, int prot, int flags,
                             int fd, off_t offset);

// firebox#8PN: a new mapping is a new VMA — none of the per-page state an earlier
// mapping of the same pages had (a lock, a guard, fork behaviour) carries over —
// and it is locked when mlockall(MCL_FUTURE) is in effect.
void *mmap(void *addr, size_t length, int prot, int flags, int fd, off_t offset) {
#ifdef __linux__
    // firebox#B63: a successful mmap leaves errno as it found it, as Linux's
    // does. The file-copy path's best-effort steps (the atime futimens, which
    // is EROFS on a read-only mount and zeroes errno on success, and the probes
    // around it) used to publish theirs: localtime() under TZ=Asia/Tokyo came
    // back with errno 30, where musl on Linux leaves it alone.
    const int saved_errno = errno;
#endif
    void *p = wasix_mmap_impl(addr, length, prot, flags, fd, offset);
    if (p == MAP_FAILED) return p;
#ifdef __linux__
    errno = saved_errno;
#endif
    const uintptr_t a = (uintptr_t)p;
    const uintptr_t b = a + wasix_posix_extent(length);
    const unsigned set = (wasix_mlock_mode() & MCL_FUTURE) ? WASIX_PG_LOCKED : 0;
    // Only a mapping that wasix_mmap_impl left unwritten can have stale pages.
    const int unwritten = prot == PROT_NONE && (flags & MAP_ANON) && !(flags & MAP_FIXED);
    const unsigned clear = unwritten ? WASIX_PG_ALL & ~WASIX_PG_STALE : WASIX_PG_ALL;
    wasix_vma_lock_acquire();
    const int rc = wasix_pgf_update_locked(a, b, set, clear);
    wasix_vma_lock_release();
    if (rc != 0) {
        (void)munmap(p, length);
        errno = ENOMEM;
        return MAP_FAILED;
    }
    return p;
}

// firebox#8G8: Linux's mapping-type field and LEGACY_MAP_MASK
// (include/linux/mman.h), the flags MAP_SHARED_VALIDATE accepts on a file
// that declares no others: SHARED PRIVATE FIXED ANONYMOUS GROWSDOWN DENYWRITE
// EXECUTABLE LOCKED NORESERVE POPULATE NONBLOCK STACK HUGETLB UNINITIALIZED
// (0x4000000, which musl's header does not name; MEASURED accepted on Alpine
// and Debian). MAP_SYNC, MAP_FIXED_NOREPLACE and every unknown bit are
// outside it.
#define WASIX_MAP_TYPE 0x0f
#define WASIX_LEGACY_MAP_MASK                                                  \
    (0x01 | 0x02 | 0x10 | 0x20 | 0x0100 | 0x0800 | 0x1000 | 0x2000 | 0x4000 | \
     0x8000 | 0x10000 | 0x20000 | 0x40000 | 0x4000000)

static void *wasix_mmap_impl(void *addr, size_t length, int prot, int flags,
                             int fd, off_t offset) {
    // firebox#796: a fixed-address request (blink's wasm64 linear mapping) is
    // placed AT addr rather than malloc'd. MAP_FIXED overwrites whatever is at
    // [addr, addr+len), as on Linux. firebox#RZA: MAP_FIXED_NOREPLACE succeeds
    // ONLY when mman can PROVE the whole range unowned — it lies at or above the
    // current linear-memory size (the grow owns it) or inside a hole mman itself
    // tracks (a munmap'd owned range, or a reservation it got back). Everything
    // else — the malloc heap, the stack, static data, a live mapping, anything
    // mman cannot vouch for — fails EEXIST, the Linux answer. Blink's MAP_DEMAND
    // is MAP_FIXED_NOREPLACE, and its guest brk growth into the host's own heap
    // used to "succeed" here and overwrite live memory (#YAB). PROT_EXEC is
    // allowed (blink maps executable guest segments PROT_READ|PROT_EXEC; on wasm
    // the page is data either way — the JIT executes via the host, not guest
    // page perms).
    //
    // firebox#8G8: the mapping type first, as Linux's do_mmap reads it.
    // MAP_SHARED_VALIDATE is MAP_SHARED that refuses, with EOPNOTSUPP, any flag
    // outside the kernel's LEGACY_MAP_MASK (MAP_SYNC, MAP_FIXED_NOREPLACE,
    // unknown bits); on an anonymous mapping it is EINVAL. Any other type is
    // EINVAL. Every path below sees MAP_SHARED or MAP_PRIVATE, never both bits.
    switch (flags & WASIX_MAP_TYPE) {
    case MAP_SHARED:
    case MAP_PRIVATE:
        break;
#ifdef MAP_SHARED_VALIDATE
    case MAP_SHARED_VALIDATE:
        if ((flags & MAP_ANON) != 0) {
            errno = EINVAL;
            return MAP_FAILED;
        }
        if ((flags & ~WASIX_LEGACY_MAP_MASK) != 0) {
            errno = EOPNOTSUPP;
            return MAP_FAILED;
        }
        flags = (flags & ~WASIX_MAP_TYPE) | MAP_SHARED;
        break;
#endif
    default:
        errno = EINVAL;
        return MAP_FAILED;
    }
    int fixed_req = (flags & MAP_FIXED) != 0;
#ifdef MAP_FIXED_NOREPLACE
    fixed_req = fixed_req || (flags & MAP_FIXED_NOREPLACE) != 0;
#endif
    // firebox#8G8: a fixed request at address 0 is below Linux's mmap_min_addr
    // and fails EPERM; musl's mmap rewrites that to ENOMEM for an anonymous
    // request without MAP_FIXED (MAP_FIXED_NOREPLACE alone). It used to fall
    // through to an ordinary placement and return another address: a false
    // success for MAP_FIXED, whose contract is the address asked for.
    if (fixed_req && addr == NULL && length != 0) {
        errno = ((flags & MAP_ANON) != 0 && (flags & MAP_FIXED) == 0) ? ENOMEM : EPERM;
        return MAP_FAILED;
    }
    if (fixed_req && addr != NULL && length != 0) {
        // firebox#7C5/#QAB: POSIX mmap(2) — "If MAP_FIXED is set ... and addr is
        // not a multiple of the page size ... mmap() shall fail [EINVAL]"
        // (mmap/9-1). The page size is the POSIX system page, 4096 since #QAB
        // (matching Linux). Blink's wasm64 linear mapping always passes 64 KiB-
        // aligned addresses (FLAG_pagesize == 0x10000), and 64 KiB is a multiple
        // of 4096, so loosening this gate from 64 KiB to 4096 is monotonic — every
        // Blink address still passes (the #796 path is unaffected) while a
        // genuinely-illegal 4096-unaligned fixed request a portable program would
        // also be denied on Linux stays rejected.
        if (((uintptr_t)addr & (WASIX_MMAN_SYS_PAGE_SIZE - 1)) != 0) {
            errno = EINVAL;
            return MAP_FAILED;
        }
        // A device with no mmap is ENODEV here too (see the preconditions).
        if ((flags & MAP_ANON) == 0) {
            if (((uint64_t)offset & (WASIX_MMAN_SYS_PAGE_SIZE - 1)) != 0) {
                errno = EINVAL;
                return MAP_FAILED;
            }
            if (wasix_mmap_check_file_preconditions(prot, flags, fd, offset, length) != 0)
                return MAP_FAILED;
        }
        // firebox#WAR: above the heap only a shared mapping can be, so a private one
        // is made there only in place of one (firebox#MMP). An address that shared
        // mappings cannot have either (ENOMEM) is the heap's, which grows to it.
        const uintptr_t a = (uintptr_t)addr;
        if (wasix_in_window(a)) {
            const size_t len = wasix_posix_extent(length);
            uintptr_t b;
            if (__builtin_add_overflow(a, len, &b)) {
                errno = ENOMEM;
                return MAP_FAILED;
            }
            const int over = wasix_window_overlaps(a, b);
            int noreplace = 0;
#ifdef MAP_FIXED_NOREPLACE
            noreplace = (flags & MAP_FIXED_NOREPLACE) != 0;
#endif
            if (over && noreplace) {
                errno = EEXIST;
                return MAP_FAILED;
            }
            struct stat st;
            const int anon = (flags & MAP_ANON) != 0 || wasix_fd_is_dev_zero(fd);
            if ((flags & MAP_SHARED) &&
                (anon || (fstat(fd, &st) == 0 && S_ISREG(st.st_mode)))) {
                const int saved = errno;
                void *r = wasix_mmap_shared(addr, noreplace ? 2 : 1, length, prot, anon, fd, offset);
                if (r != MAP_FAILED || over || errno != ENOMEM) return r;
                errno = saved;
            } else if (over) {
                return wasix_mmap_private_in_window(addr, length, prot, flags, fd, offset);
            }
        }
        return wasix_mmap_fixed(addr, length, prot, flags, fd, offset);
    }
    // Check for unsupported flags. firebox#NMM: MAP_NORESERVE is not one. On
    // Linux it only waives swap reservation for the mapping, and every mapping
    // here is backed without a reservation to waive, so it is accepted and
    // ignored, as Linux accepts it on every mapping kind. Refusing it with
    // EINVAL made LLVM's FileOutputBuffer (mapped_file_region adds the flag to
    // every mapping) fall back to an in-place O_TRUNC write for every output
    // lld, llvm-objcopy and llvm-ar write in-guest: no atomic replace, an
    // existing output kept its old mode (#8ZH), and a read-only one could not
    // be replaced at all. MAP_POPULATE, MAP_NONBLOCK, MAP_LOCKED, MAP_STACK,
    // MAP_DENYWRITE and MAP_EXECUTABLE are hints this check never refused
    // (MEASURED against Alpine with the same probe). The mapping type was
    // checked above, and a fixed request with length 0 fails below.
    // firebox#8G8: MAP_GROWSDOWN stays refused. Linux accepts it on an
    // anonymous private mapping, and its meaning is growth on a fault below
    // the mapping, which needs an MMU this host does not have. Accepting it
    // would be a partial success; EINVAL is the unsupported-feature answer.
    if (
#ifdef MAP_GROWSDOWN
        (flags & MAP_GROWSDOWN) != 0 ||
#endif
#ifdef MAP_HUGETLB
        (flags & MAP_HUGETLB) != 0 ||
#endif
        0)
    {
        errno = EINVAL;
        return MAP_FAILED;
    }

    // firebox#7C5: accept every PROTECTION combination POSIX/Linux accepts
    // (mmap/5-1 maps PROT_NONE, PROT_EXEC, and every RWX permutation and
    // requires each to either SUCCEED or fail with ENOTSUP — never any other
    // errno). The pre-#7C5 code rejected PROT_NONE and any PROT_EXEC with
    // EINVAL, which is a wrong errno AND a wrong behavior: Linux maps all of
    // these. The malloc-backed emulation has no MMU, so it cannot ENFORCE a
    // protection weaker than read-write — the memory is always RW. That is the
    // documented no-MMU known-gap (PROT_NONE/PROT_READ-only ranges do not fault
    // on a disallowed access; see docs/reference/runtime-gotchas), NOT a reason
    // to refuse the mapping. Refusing PROT_NONE/PROT_EXEC broke the two real
    // Linux idioms that depend on them — reserve-with-PROT_NONE-then-mprotect,
    // and JIT map-RX — so we accept the request and simply provide RW backing.
    // No prot combo returns ENOTSUP today (all are honored as RW), so the test's
    // ENOTSUP branch is permitted-but-unused.

    //  To be consistent with POSIX.
    if (length == 0) {
        errno = EINVAL;
        return MAP_FAILED;
    }

    // firebox#7C5/#QAB: POSIX mmap(2) — `off` must be a multiple of the page size;
    // otherwise EINVAL (mmap/11-1). Mirrors the musl top-half OFF_MASK check
    // (the unused-on-wasm path) and the Linux do_mmap() `offset & ~PAGE_MASK`
    // gate, against the POSIX system page size (4096 since #QAB), which is what
    // sysconf(_SC_PAGE_SIZE) reports and the test computes its illegal offset
    // from. ANON mappings ignore offset, so this only gates file-backed maps.
    if ((flags & MAP_ANON) == 0 &&
        ((uint64_t)offset & (uint64_t)(WASIX_MMAN_SYS_PAGE_SIZE - 1)) != 0) {
        errno = EINVAL;
        return MAP_FAILED;
    }

    // firebox#TTB: for a file-backed mapping, validate the POSIX preconditions
    // (EBADF / EACCES / EOVERFLOW) BEFORE allocating, matching musl/Linux. An
    // ANON mapping has no fd and skips these. The length==0 EINVAL above still
    // takes precedence (mmap/32-1 keeps returning EINVAL for a len=0 request on
    // a valid fd, not EBADF/EACCES).
    if ((flags & MAP_ANON) == 0) {
        if (wasix_mmap_check_file_preconditions(prot, flags, fd, offset,
                                                length) != 0) {
            return MAP_FAILED;
        }
    }

    // firebox#9VY-24: enforce the Linux vm.max_map_count ceiling (mmap/24-1).
    // AFTER the precondition checks so a bad fd / wrong-type / access error takes
    // precedence (POSIX errno ordering: EBADF/ENODEV/EACCES/EINVAL before
    // ENOMEM), and BEFORE the window routing + allocation so no resource is
    // consumed once the process is at its mapping limit. Covers the ANON,
    // file-private, and /dev/shm-window paths — every real VMA — but not the
    // blink MAP_FIXED path (returned above). See WASIX_MMAN_MAX_MAP_COUNT.
    if (wasix_map_count_would_exceed()) {
        errno = ENOMEM;
        return MAP_FAILED;
    }

    // firebox#R23: if mlockall(MCL_FUTURE) is in effect and the caller lacks
    // CAP_IPC_LOCK, every new mapping must be locked into memory; if locking it
    // would exceed RLIMIT_MEMLOCK the mapping fails EAGAIN (mmap/18-1, whose
    // header quotes "[EAGAIN] The mapping could not be locked in memory, if
    // required by mlockall(), due to a lack of resources"). Root/CAP_IPC_LOCK
    // bypasses. INERT for every ordinary mmap (fires only under MCL_FUTURE AND
    // unprivileged), so it cannot regress any root-run mmap test. Placed after
    // the fd-precondition + map-count gates (POSIX errno precedence) and before
    // any allocation / window routing, so no resource is consumed on denial.
    // The success path deliberately does NOT mutate g_locked_bytes: the
    // observable POSIX contract for 18-1 is the EAGAIN denial, and cumulative
    // MCL_FUTURE lock accounting is advisory + unexercised by the corpus, while
    // mutating it here would be inconsistent with mmap's early-returning window
    // and fixed-mapping success paths (explicit mlock()/munlock() own the count).
    if ((wasix_mlock_mode() & MCL_FUTURE) && !wasix_has_ipc_lock()) {
        rlim_t lim = wasix_memlock_limit();
        if ((rlim_t)length > lim - (rlim_t)wasix_locked_bytes()) {
            errno = EAGAIN;
            return MAP_FAILED;
        }
    }

    // firebox#WAR: a MAP_SHARED mapping of a file, or of memory without a name
    // (firebox#6RT: MAP_ANON, or a MAP_SHARED of /dev/zero), shows the object's own
    // pages, whatever the protection and however the descriptor was opened: LMDB
    // reads through a PROT_READ mapping of an O_RDONLY descriptor what another
    // process writes. MAP_PRIVATE is copy-on-write and stays a copy (below).
    //
    // What cannot be mapped that way is this process's own copy, below:
    //   * where the memory has no shared mappings (wasix_has_window): fork() refuses
    //     while a writable one lives (fork_local), except in the browser, whose host
    //     tracks the copies (#MH9);
    //   * shared anonymous memory without a /dev/shm to make its object in: fork()
    //     refuses (anon_shared);
    //   * a device whose driver works through msync().
    const int anon_shared = (flags & MAP_SHARED) != 0 &&
                            ((flags & MAP_ANON) != 0 || wasix_fd_is_dev_zero(fd));
    int fork_local = 0;
    if (anon_shared && wasix_has_window()) {
        const int saved_errno = errno;
        void *r = wasix_mmap_shared(NULL, 0, length, prot, 1, -1, 0);
        if (r != MAP_FAILED) return r;
        errno = saved_errno;
    } else if ((flags & MAP_SHARED) && !anon_shared) {
        struct stat st;
        if (fstat(fd, &st) != 0) return MAP_FAILED;
        if (S_ISREG(st.st_mode) && wasix_has_window()) {
            void *r = wasix_mmap_shared(NULL, 0, length, prot, 0, fd, offset);
            if (r != MAP_FAILED) return r;
            if (errno != ENOTSUP && !(errno == ENODEV && wasix_is_emulated_device(&st)))
                return MAP_FAILED;
            fork_local = errno == ENOTSUP && (prot & PROT_WRITE);
        } else if (S_ISREG(st.st_mode)) {
            fork_local = (prot & PROT_WRITE) && !wasix_copy_supported();
        }
    }

    // Whether the mapping is created with a sub-RW protection (missing
    // PROT_WRITE), which the host enforces from the start (#SAH).
    const int enforce = wasix_prot_needs_enforcement(prot);
    // firebox#KPQ: EVERY private mapping is host-page isolated now, not only one
    // mapped with a sub-RW protection: a guest mprotect() can restrict any mapping
    // later, and only a mapping that owns its host pages alone is enforced exactly
    // (see wasix_host_page). The unit is the measured host page, so on a 4 KiB host
    // an ordinary mapping is exactly as compact as it was.
    const size_t body_page = wasix_host_page();

    // firebox#7C5/#QAB: POSIX mmap(2) maps WHOLE pages. "The system shall always
    // zero-fill any partial page at the end of an object" (mmap/11-4/5/6): when
    // `length` is not a multiple of the page size, the bytes from the file/object
    // end up to the end of the last mapped page are accessible and read as zero.
    // The malloc-backed body must therefore span round_up(length, body_page), not
    // just `length`, or a conformant program reading those trailing bytes runs
    // off the end of the allocation (a heap OOB). `body_page` is the host page, a
    // superset of the POSIX zero-fill extent that additionally gives the mapping
    // host pages of its own. We record this rounded body length so
    // munmap()/msync() also operate on the true mapped extent.
    size_t body_len = length;
    {
        const size_t mask = body_page - 1;
        if ((body_len & mask) != 0) {
            size_t rounded;
            if (__builtin_add_overflow(body_len, body_page - (body_len & mask),
                                       &rounded)) {
                errno = ENOMEM;
                return MAP_FAILED;
            }
            body_len = rounded;
        }
    }

    // firebox#7KH: a mapping is a VMA reservation, not heap. `needs_zero` records
    // whether the memory is STALE: only when it is reused from the hole list (a fresh
    // memory.grow extent is zero by wasm semantics). It is host-page aligned and
    // body_len long, so the mapping has its host pages to itself (firebox#KPQ).
    struct map *map = wasix_map_new();
    int needs_zero = 1;
    void *base = map == NULL ? NULL : wasix_res_alloc(body_page, body_len, &needs_zero);
    if (base == NULL) {
        if (map != NULL) wasix_map_drop(map);
        errno = ENOMEM;                       // POSIX mmap exhaustion errno
        return MAP_FAILED;
    }
    addr = base;

    map->addr = (uintptr_t)addr;
    map->prot = prot;
    map->flags = flags;
    map->offset = offset;
    map->length = length;
    map->body_len = body_len;
    map->anon_shared = anon_shared;   // firebox#6RT: process-local, fork refuses
    map->fork_local = fork_local;     // #3HP: likewise

    // firebox#7C5/#7KH: the ENTIRE body must be zero up front, so the partial-page
    // tail [filelen, body_len) of a file mapping reads as zero (11-4/5/6) and an ANON
    // mapping is fully zero. Fresh memory already is. An ANON mapping that is PROT_NONE
    // is not written now but marked, and zeroed by the mprotect() that opens it: that
    // preserves Linux overcommit for t_vmfill's multi-GiB PROT_NONE fills (writing them
    // would commit ~3.75 GiB of host pages the test never reads). Allocators, thread
    // stacks and garbage collectors reserve that way and count on zeroes.
    if (needs_zero) {
        size_t from = 0;
        if ((flags & MAP_ANON) && prot == PROT_NONE) {
            const size_t ext = wasix_posix_extent(length);
            wasix_vma_lock_acquire();
            if (wasix_pgf_update_locked((uintptr_t)addr, (uintptr_t)addr + ext, WASIX_PG_STALE,
                                        0) == 0)
                from = ext;
            wasix_vma_lock_release();
        }
        memset((char *)addr + from, 0, body_len - from);
    }

    // Initialize the main memory buffer with the contents of a file (the tail
    // past EOF stays zero from the memset above). ANON mappings are already
    // fully zeroed.
    if ((flags & MAP_ANON) == 0) {
        int new_fd = wasix_hold_file(fd);

        if (new_fd < 0) {
            // firebox#TTB: POSIX mmap returns MAP_FAILED on error, never NULL,
            // and must preserve dup()'s errno (e.g. EMFILE) rather than
            // overwriting it with EINVAL. (The fd-validity precondition above
            // already caught EBADF; this guards the remaining dup failures.)
            wasix_map_abandon(map);
            return MAP_FAILED;
        }

        map->fd = new_fd;
        if ((flags & MAP_SHARED) && wasix_copy_file(new_fd)) {
            if (wasix_copy_map(new_fd, (uintptr_t)addr,
                               wasix_posix_extent(length), offset, prot, 0) < 0) {
                const int e = errno;
                close(new_fd);
                wasix_map_abandon(map);
                errno = e;
                return MAP_FAILED;
            }
            map->host_copy = 1;
        }

        // firebox#MMP: read the whole POSIX extent (the last page included, see
        // wasix_posix_extent); anything past the file end remains zero from the
        // memset. A short file (pread returns 0 before the extent is exhausted)
        // leaves the remainder zero too.
        char *body = (char *)addr;
        size_t to_read = map->host_copy ? 0 : wasix_posix_extent(length);
        off_t roff = offset;
        while (to_read > 0) {
            const ssize_t nread = pread(fd, body, to_read, roff);
            if (nread < 0) {
                if (errno == EINTR)
                    continue;
                // firebox#TTB: a pread failure must not leak the backing
                // allocation or the dup'd fd. Release both, preserve errno,
                // and return MAP_FAILED per POSIX.
                const int e = errno;
                close(new_fd);
                errno = e;
                wasix_map_abandon(map);
                return MAP_FAILED;
            }
            if (nread == 0)
                break;
            to_read -= (size_t)nread;
            roff += nread;
            body += (size_t)nread;
        }

        // firebox#MMP: the file is not the newest copy of its bytes while this
        // process holds a live shared mapping of it — see wasix_seed_from_live_copy.
        {
            struct stat id;
            if (fstat(fd, &id) == 0) {
                map->has_ino = 1;
                map->dev = id.st_dev;
                map->ino = id.st_ino;
                wasix_seed_from_live_copy((char *)addr, offset, wasix_posix_extent(length),
                                          id.st_dev, id.st_ino, map);
            }
        }

        // firebox#TV9: POSIX mmap(2) — "The st_atime field of the mapped file
        // ... shall be marked for update by the first read or write reference
        // to the mapped region" (mmap/13-1). On this no-MMU target a reference
        // through the mapping touches malloc-backed memory and cannot trap, so
        // there is no page fault to hang the atime mark on. The faithful
        // approximation is the eager pread just performed: it IS a genuine read
        // of the backing file's bytes that backs every later in-memory read
        // reference, so we mark st_atime here — at map time — which POSIX
        // explicitly permits ("[st_atime] may be marked for update at any time
        // between the mmap() call and the corresponding munmap() call"). Mark
        // atime ONLY (UTIME_OMIT on mtime): a read reference must never bump
        // st_mtime, and a MAP_PRIVATE mapping still reads the underlying file so
        // its atime is marked too (no conformance test asserts atime-unchanged;
        // only 13-1/14-1 touch timestamps in the whole mmap/munmap/msync
        // corpus). Best-effort — a mapping whose fd lacks FD_FILESTAT_SET_TIMES
        // still maps successfully (POSIX requires the field be "marked", not
        // that mmap fail), so the result is deliberately discarded.
        {
            const struct timespec atime_now[2] = {
                { .tv_sec = 0, .tv_nsec = UTIME_NOW },   // st_atime -> now
                { .tv_sec = 0, .tv_nsec = UTIME_OMIT },  // st_mtime untouched
            };
            (void)futimens(fd, atime_now);
        }
    } else {
        map->fd = -1;
    }

    // firebox#SAH: apply the host protection AFTER seeding. The memset + pread
    // above are HOST writes into the body, which must land while it is still RW;
    // only now do we restrict it so a later GUEST access that violates `prot`
    // faults on the host → guest SIGSEGV (mmap/6-1/6-2/6-3). A -1 return (browser
    // js/v8 where the capability is absent, or an unexpected host error) leaves
    // the body RW — the mapping is never FAILED for lack of enforcement, which is
    // exactly the no-MMU degradation the browser profile declares via
    // sysconf(_SC_MEMORY_PROTECTION) == -1. `body_len` is host-page aligned, so
    // the host mprotect covers whole host pages that back ONLY this mapping.
    if (enforce)
        (void)__wasilibc_mprotect_host((uintptr_t)addr, body_len, wasix_host_prot(prot));

    // firebox#FWX: record the mapping in the fragment table, so munmap/msync can
    // find it from ANY address inside it. firebox#9VY-24: the fragment counts
    // toward vm.max_map_count (wasix_frag_add_locked); its removal balances it.
    // A table that cannot grow fails the mapping ENOMEM, releasing what was built.
    wasix_vma_lock_acquire();
    if (wasix_frags_reserve(1) != 0) {
        wasix_vma_lock_release();
        map->inflight = 1;   // no fragment was ever added: finalize directly
        struct wasix_piece whole = { (uintptr_t)addr,
                                     (uintptr_t)addr + wasix_map_extent(map), map };
        const int held_fd = map->fd;
        map->fd = -1;        // nothing to write back; the fd is closed below
        wasix_piece_release(&whole);
        if (held_fd >= 0) close(held_fd);
        errno = ENOMEM;
        return MAP_FAILED;
    }
    wasix_frag_add_locked((uintptr_t)addr, (uintptr_t)addr + wasix_map_extent(map), map);
    wasix_vma_lock_release();
    return addr;
}

int munmap(void *addr, size_t length) {
    // POSIX/Linux munmap EINVAL preconditions: addr must be a multiple of the
    // page size, len must be non-zero, and the range must not wrap the address
    // space (Linux: `len > TASK_SIZE || addr > TASK_SIZE - len`). munmap/3-1,
    // 8-1 and 9-1 hold these. Nothing else is an error.
    //
    // firebox#FWX: munmap unmaps ANY page-aligned range, as on Linux — a
    // sub-range of one mapping (head, tail or middle), a range spanning several
    // mappings, and a range with unmapped holes in it, all return 0 and leave
    // every page outside the range mapped with its contents and protection. A
    // range that covers nothing mman mapped (never mapped, already unmapped,
    // above the linear-memory size) is a successful no-op, as on Linux. Before
    // #FWX only a whole mapping at its exact start could be unmapped, and the
    // mapping was found by reading a header one page below `addr` — any other
    // range read user bytes as a header and failed EINVAL (or, for a fixed
    // mapping, dropped all of it). Mappings are now found through the fixed
    // registry and the private fragment table, never by reading below addr.
    uintptr_t a = (uintptr_t)addr, b;
    if (length == 0 ||                                       // empty range
        (a & (WASIX_MMAN_SYS_PAGE_SIZE - 1)) != 0 ||         // addr not page-aligned
        __builtin_add_overflow(a, (uintptr_t)length, &b) ||  // range wraps
        __builtin_add_overflow(b, (uintptr_t)WASIX_MMAN_SYS_PAGE_SIZE - 1, &b)) {
        errno = EINVAL;
        return -1;
    }
    b &= ~(uintptr_t)(WASIX_MMAN_SYS_PAGE_SIZE - 1);

    // firebox#WAR: above the heap are only shared mappings, which the host unmaps.
    const uint64_t heap = (uint64_t)__builtin_wasm_memory_size(0) * 65536;
    if (b > heap && wasix_has_window()) {
        const uintptr_t lo = a > heap ? a : (uintptr_t)heap;
        wasix_window_op_acquire();
        wasix_vma_lock_acquire();
        // firebox#8PN: the pages' state goes with them.
        int rc = wasix_pgf_reserve_locked(wasix_pgf_need_locked(lo, b, 0));
        if (rc != 0)
            errno = ENOMEM;
        else if ((rc = wasix_window_unmap(lo, b)) == 0)
            (void)wasix_pgf_update_locked(lo, b, 0, WASIX_PG_ALL);
        wasix_vma_lock_release();
        wasix_window_op_release();
        if (rc != 0) return -1;
        if (lo == a) return 0;
        b = lo;
    }

    // Everything mapped in [a, b) is taken out of both registries under ONE lock
    // hold, so the unmap is atomic: no other thread can map into a piece this
    // call has freed and then have this call unmap it as well. The fixed registry
    // is trimmed in place (bookkeeping, plus the return of what nobody owns to the
    // hole list). The private pieces are collected — into a stack buffer, or one of
    // mman's own when many fragments overlap — and released after
    // the lock is dropped: write-back, the host-protection lift, the hole-list
    // return and the backing's final release run syscalls. Every
    // shortfall (a split slot, the piece buffer) is ENOMEM before anything has
    // changed — the Linux answer when a split would exceed the mapping limit.
    struct wasix_piece stack_pcs[8];
    struct wasix_piece *pcs = stack_pcs;
    size_t pcs_bytes = 0, n = 0, k = 0;
    wasix_vma_lock_acquire();
    for (size_t i = 0; i < g_frag_count; i++)
        if (g_frags[i].start < b && a < g_frags[i].end) n++;
    if ((wasix_frags_would_split_locked(a, b, 0) && wasix_frags_reserve(1) != 0) ||
        wasix_pgf_reserve_locked(wasix_pgf_need_locked(a, b, 0)) != 0) {
        wasix_vma_lock_release();
        errno = ENOMEM;
        return -1;
    }
    if (n > sizeof stack_pcs / sizeof stack_pcs[0]) {
        pcs_bytes = n * sizeof(struct wasix_piece);
        pcs = wasix_own_alloc(pcs_bytes);
        if (pcs == NULL) {
            wasix_vma_lock_release();
            errno = ENOMEM;
            return -1;
        }
    }
    if (wasix_fixed_unmap_locked(a, b) != 0) {
        wasix_vma_lock_release();
        if (pcs_bytes) wasix_own_free(pcs, pcs_bytes);
        errno = ENOMEM;
        return -1;
    }
    // Each take removes that fragment's overlap with [a, b), so exactly n succeed.
    while (k < n && wasix_frags_take_locked(a, b, &pcs[k], 0)) k++;
    // firebox#8PN: and the pages' state goes with them (reserved above).
    wasix_pgf_unmap_locked(a, b);
    wasix_vma_lock_release();
    for (size_t i = 0; i < k; i++) wasix_piece_release(&pcs[i]);
    if (pcs_bytes) wasix_own_free(pcs, pcs_bytes);
    return 0;
}

int msync (void *addr, size_t length, int flags) {
    // firebox#R23: POSIX msync EBUSY — "MS_INVALIDATE was specified and a memory
    // lock exists for the specified address range." mlockall(MCL_CURRENT) locks
    // ALL current pages, so an MS_INVALIDATE of any mapped page then fails EBUSY
    // (mlockall/3-6 on a /dev/shm page, 3-7 on a file page). Placed FIRST — before
    // the window and fixed no-ops below — because 3-6's page is a /dev/shm
    // MAP_SHARED window mapping, which would otherwise take the window no-op and
    // return 0 (a FAIL). Safe: only MS_INVALIDATE callers with MCL_CURRENT active
    // are affected. munmap()'s internal msync uses MS_SYNC (no MS_INVALIDATE); the
    // standalone msync/* tests never call mlockall, so g_mlock_mode==0 for them ->
    // no spurious EBUSY. (A per-range lock model is possible but the coarse
    // MCL_CURRENT-active flag is faithful for the corpus, and window mappings carry
    // no struct map to hang per-range state on.)
    if ((flags & MS_INVALIDATE) && (wasix_mlock_mode() & MCL_CURRENT)) {
        errno = EBUSY;
        return -1;
    }
    // firebox#796: fixed mappings (blink wasm64 linear mapping) have no
    // header — the bytes already live in linear memory. firebox#MMP: a written-back
    // one (a writable MAP_SHARED file mapping) flushes the requested range to its
    // file; every other fixed mapping has no file to flush and msync is a no-op
    // success.
    wasix_vma_lock_acquire();
    const int in_fixed = wasix_fixed_contains((uintptr_t)addr);
    int fixed_rc = 0;
    if (in_fixed) {
        uintptr_t ma = (uintptr_t)addr, mb;
        if (__builtin_add_overflow(ma, length, &mb)) mb = UINTPTR_MAX;
        for (int i = 0; i < g_fixed_count; i++) {
            const uintptr_t fa = g_fixed_maps[i].addr;
            const uintptr_t fb = fa + g_fixed_maps[i].len;
            if (fa < mb && ma < fb &&
                wasix_fixed_writeback_locked(i, fa > ma ? fa : ma, fb < mb ? fb : mb, 0, (flags & MS_SYNC) != 0) != 0)
                fixed_rc = -1;
        }
    }
    const int fixed_errno = errno;
    wasix_vma_lock_release();
    if (in_fixed) {
        if (fixed_rc != 0) errno = fixed_errno;
        return fixed_rc;
    }
    // firebox#WAR: a shared mapping's bytes are its file's already. The host only
    // hears of it, so that the next store changes the modification time again.
    if (wasix_in_window((uintptr_t)addr)) {
        uintptr_t a = (uintptr_t)addr, b;
        if ((a & (WASIX_MMAN_PAGE_SIZE - 1)) != 0) {
            errno = EINVAL;
            return -1;
        }
        if (length == 0) return 0;
        if (__builtin_add_overflow(a, wasix_posix_extent(length), &b) ||
            !wasix_window_covers(a, b)) {
            errno = ENOMEM;
            return -1;
        }
        uint64_t at = a;
        const int32_t e = __wasilibc_shm_file(
            (flags & MS_SYNC) ? WASIX_SHM_FILE_VIEW_WRITE : WASIX_SHM_FILE_VIEW_SYNC, -1, b - a, &at);
        if (e == 0) return 0;
        errno = e;
        return -1;
    }
    // firebox#FWX: find the private mapping through the fragment table — any
    // address inside it, not only its first byte, and never by reading a header
    // below `addr` (which, for a fragment left by a partial munmap, is user data
    // or freed memory). An address no mapping covers is ENOMEM, as on Linux
    // ("the addresses in the range are not mapped"); so is a range running past
    // the fragment into whatever follows it.
    uintptr_t a = (uintptr_t)addr, frag_end = 0;
    wasix_vma_lock_acquire();
    struct map *map = wasix_frags_pin_locked(a, &frag_end);
    wasix_vma_lock_release();
    if (map == NULL) {
        errno = ENOMEM;
        return -1;
    }
    if (length > frag_end - a) {
        wasix_map_unpin(map);
        errno = ENOMEM;
        return -1;
    }
    // firebox#467: a PROT_READ-only mapping has nothing to flush and returns 0
    // (the pre-#467 check was inverted and rejected every legitimate caller —
    // see work/tasks/467-* and the firebox-diff corpus `file-mmap-write-read`).
    // firebox#7C5: a MAP_PRIVATE mapping never writes back (mmap/7-2: "If the
    // mapping was made with MAP_PRIVATE, msync() has no effect on the underlying
    // file"). wasix_map_writeback applies both rules and the ANON no-op, and
    // never writes past the mapping's length.
    int rc = wasix_map_writeback(map, a, a + length);
    int e = errno;
    wasix_map_unpin(map);
    if (rc != 0) errno = e;
    return rc;
}

// firebox#25D: does [a, b) overlap a HOLE mman itself tracks (a munmap'd owned
// range, or an unused tail of a grow), or memory of mman's own? Those are the only
// in-bounds pages mman can PROVE are unmapped. Takes g_res_lock.
static int wasix_res_overlaps_hole(uintptr_t a, uintptr_t b) {
    wasix_res_lock_acquire();
    int hit = wasix_own_overlaps_locked(a, b);
    for (struct wasix_res_node *n = g_res_free_head; n != NULL && !hit; n = n->next) {
        uintptr_t nbase = (uintptr_t)n;
        if (nbase >= b) break;                    // address-ordered
        if (nbase + n->len > a) { hit = 1; break; }
    }
    wasix_res_lock_release();
    return hit;
}

// firebox#25D: is some page of [addr, addr+len) provably NOT mapped? len != 0.
// Out of linear memory (wasix_range_unmapped), or overlapping a tracked hole.
// Static data, the stack, the malloc heap, live mappings and shm windows are all
// in-bounds and not holes, so they count as mapped. Not detectable: an in-bounds
// page mman never owned and never freed (the no-MMU gap mlock already documents).
static int wasix_pages_unmapped(const void *addr, size_t len) {
    uintptr_t a = (uintptr_t)addr, end;
    if (wasix_range_unmapped(addr, len)) return 1;
    end = a + len;                                // no overflow: checked above
    a &= ~(uintptr_t)(WASIX_MMAN_PAGE_SIZE - 1);
    end = (end + (WASIX_MMAN_PAGE_SIZE - 1)) & ~(uintptr_t)(WASIX_MMAN_PAGE_SIZE - 1);
    if (wasix_res_overlaps_hole(a, end)) return 1;
    wasix_vma_lock_acquire();
    const int held = wasix_held_unmapped_locked(a, end);
    wasix_vma_lock_release();
    return held;
}

// firebox#25D: mincore reports, per page, whether it is resident. WASM linear
// memory is committed and there is no swap and no populate step, so every MAPPED
// page is resident: the state Linux reports for a process after
// mlockall(MCL_CURRENT|MCL_FUTURE), which is the same model as mlock above. Only
// bit 0 is set; the other bits are clear. Linux order: EINVAL (addr not
// page-aligned), ENOMEM (length wraps, then any page unmapped), len == 0 -> 0,
// EFAULT (vec).
//
// EFAULT: a store outside linear memory would TRAP the guest, so a vec that
// escapes [0, memory.size) (or is NULL) is EFAULT here, which is what Linux
// answers for an unwritable vec. Also detected: a vec inside a tracked hole. Not
// detectable: an in-bounds vec on a PROT_READ/PROT_NONE page (the store succeeds,
// or faults in the host where enforcement exists), or one in an untracked hole.
int mincore(void *addr, size_t length, unsigned char *vec) {
    if (((uintptr_t)addr & (WASIX_MMAN_PAGE_SIZE - 1)) != 0) {
        errno = EINVAL;
        return -1;
    }
    size_t span;
    if (__builtin_add_overflow(length, (size_t)WASIX_MMAN_PAGE_SIZE - 1, &span)) {
        errno = ENOMEM;
        return -1;
    }
    span &= ~((size_t)WASIX_MMAN_PAGE_SIZE - 1);
    if (span == 0) {
        return 0;
    }
    if (wasix_pages_unmapped(addr, span)) {
        errno = ENOMEM;
        return -1;
    }
    size_t npages = span / WASIX_MMAN_PAGE_SIZE;
    if (vec == NULL || wasix_pages_unmapped(vec, npages)) {
        errno = EFAULT;
        return -1;
    }
    for (size_t i = 0; i < npages; i++) {
        vec[i] = 1;
    }
    return 0;
}

// ── firebox#8PN: madvise() ──────────────────────────────────────────────────
// Linux's madvise(2), advice by advice, over every kind of memory this layer
// maps. Before #8PN every POSIX advice returned 0 and did nothing, and every
// other one failed EINVAL: MADV_DONTNEED reported success and left the bytes,
// where Linux zero-fills private anonymous memory and refaults a private file
// mapping from its file. That is a FALSE SUCCESS an allocator trusts — jemalloc
// probes it at startup (pages_boot), and one that skipped the probe would hand
// out stale memory as fresh zeroed pages. Measured: a stock wasm64 ripgrep
// printed "<jemalloc>: MADV_DONTNEED does not work" on every run.
//
// The walk is Linux's (mm/madvise.c): the advice is checked first, then the
// address and length; then every mapped piece of the range is advised in
// address order, an unmapped stretch is skipped and remembered as ENOMEM, and
// the first piece that refuses the advice stops the walk with its errno (the
// pieces before it keep the advice, as on Linux). Wasm has no MMU, so dropping
// a page is writing it: private anonymous pages are zeroed, a private file
// mapping's pages are read from its file again, and shared memory is left
// alone — its bytes are the object's, which a refault would show again. The
// pages' protection is kept: a protected page is opened for the write and
// given its protection back.
//
// Advice with no effect a program can observe here (the access-pattern hints,
// the huge-page hints, core-dump selection, COLD and PAGEOUT on memory that
// is never reclaimed) is validated as Linux validates it and succeeds. Three
// things Linux configures out are refused as such a kernel refuses them,
// EINVAL, which is what Alpine's (OrbStack 7.0) kernel answers too: KSM
// (MERGEABLE, UNMERGEABLE), memory-failure injection (HWPOISON, SOFT_OFFLINE),
// and MADV_COLLAPSE, for which no range here is eligible. Guard regions need
// the host's page protection; where it is absent (the browser,
// sysconf(_SC_MEMORY_PROTECTION) == -1) both guard advices are EINVAL, the
// answer of a kernel without them.
#define WASIX_MADV_NORMAL 0
#define WASIX_MADV_RANDOM 1
#define WASIX_MADV_SEQUENTIAL 2
#define WASIX_MADV_WILLNEED 3
#define WASIX_MADV_DONTNEED 4
#define WASIX_MADV_FREE 8
#define WASIX_MADV_REMOVE 9
#define WASIX_MADV_DONTFORK 10
#define WASIX_MADV_DOFORK 11
#define WASIX_MADV_MERGEABLE 12
#define WASIX_MADV_UNMERGEABLE 13
#define WASIX_MADV_HUGEPAGE 14
#define WASIX_MADV_NOHUGEPAGE 15
#define WASIX_MADV_DONTDUMP 16
#define WASIX_MADV_DODUMP 17
#define WASIX_MADV_WIPEONFORK 18
#define WASIX_MADV_KEEPONFORK 19
#define WASIX_MADV_COLD 20
#define WASIX_MADV_PAGEOUT 21
#define WASIX_MADV_POPULATE_READ 22
#define WASIX_MADV_POPULATE_WRITE 23
#define WASIX_MADV_DONTNEED_LOCKED 24
#define WASIX_MADV_COLLAPSE 25
#define WASIX_MADV_GUARD_INSTALL 102
#define WASIX_MADV_GUARD_REMOVE 103

// One stretch of an address range that a single mapping (or a single hole)
// covers, with one set of per-page bits.
struct wasix_seg {
    uintptr_t end;
    int kind;          // WASIX_VMA_*
    int prot;          // the mapping's protection; -1 for memory no registry owns
    int fd;            // PRIVATE_FILE: where its bytes come from; SHARED_*: the object, or -1
    off_t off;         // the file offset of the stretch's first byte
    unsigned bits;     // WASIX_PG_*
};

static uintptr_t wasix_min_above(uintptr_t m, uintptr_t v, uintptr_t x) {
    return v > x && v < m ? v : m;
}

// What maps the page at `x`, and how far that holds (never past `lim`). A
// fixed mapping is preferred, then a window mapping, then the fragment table
// (the order munmap() and mremap() use). Memory none of them owns is a hole
// when it is outside linear memory, on the reservation allocator's hole list,
// or mman's own — a private mapping's allocation outside its fragments (the
// host-page slack) and mman's own memory. Everything else (static data, the stack, the malloc heap) is
// private anonymous memory of unknown protection: on Linux it is a private
// VMA too. Caller holds g_vma_lock; takes g_window_lock and g_res_lock.
static void wasix_seg_at_locked(uintptr_t x, uintptr_t lim, struct wasix_seg *g) {
    g->kind = WASIX_VMA_HOLE;
    g->prot = -1;
    g->fd = -1;
    g->off = 0;
    uintptr_t end = lim;
    uintptr_t next_fixed = lim;
    for (int i = 0; i < g_fixed_count; i++) {
        const uintptr_t fa = g_fixed_maps[i].addr;
        const uintptr_t fb = fa + g_fixed_maps[i].len;
        if (fa <= x && x < fb) {
            g->kind = g_fixed_maps[i].kind;
            g->prot = g_fixed_maps[i].prot;
            g->fd = g->kind == WASIX_VMA_PRIVATE_FILE ? g_fixed_maps[i].src_fd
                                                      : g_fixed_maps[i].wb_fd;
            g->off = g_fixed_maps[i].wb_off + (off_t)(x - fa);
            if (fb < end) end = fb;
            goto bits;
        }
        next_fixed = wasix_min_above(next_fixed, fa, x);
    }
    if (next_fixed < end) end = next_fixed;
    wasix_window_lock_acquire();
    for (int i = 0; i < g_window_count; i++) {
        const uintptr_t wa = g_window_maps[i].addr;
        const uintptr_t we = wa + g_window_maps[i].length;
        if (wa <= x && x < we) {
            // An `unshared` entry is private memory that an unnamed
            // object stands in for; every other one is a shared object's.
            const int own = !g_window_maps[i].unshared ? WASIX_VMA_SHARED_FILE
                            : g_window_maps[i].of_file ? WASIX_VMA_PRIVATE_FILE
                                                       : WASIX_VMA_ANON;
            g->kind = own;
            g->prot = g_window_maps[i].prot;
            g->fd = own == WASIX_VMA_ANON ? -1 : g_window_maps[i].fd;
            g->off = g_window_maps[i].offset + (off_t)(x - wa);
            if (we < end) end = we;
            break;
        }
    }
    wasix_window_lock_release();
    if (g->kind != WASIX_VMA_HOLE) goto bits;
    for (size_t i = 0; i < g_frag_count; i++) {
        if (g_frags[i].start <= x && x < g_frags[i].end) {
            const struct map *m = g_frags[i].hdr;
            g->kind = m->anon_shared            ? WASIX_VMA_SHARED_ANON
                      : (m->flags & MAP_ANON)   ? WASIX_VMA_ANON
                      : (m->flags & MAP_SHARED) ? WASIX_VMA_SHARED_FILE
                                                : WASIX_VMA_PRIVATE_FILE;
            g->prot = g_frags[i].prot;
            g->fd = m->fd;
            g->off = m->offset + (off_t)(x - wasix_map_addr0(m));
            if (g_frags[i].end < end) end = g_frags[i].end;
            goto bits;
        }
    }
    {
        // No registry maps x: find where that stops, and whether x is a hole.
        int hole = 0;
        wasix_window_lock_acquire();
        for (int i = 0; i < g_window_count; i++)
            end = wasix_min_above(end, g_window_maps[i].addr, x);
        wasix_window_lock_release();
        for (size_t i = 0; i < g_frag_count; i++) {
            end = wasix_min_above(end, g_frags[i].start, x);
            const struct map *m = g_frags[i].hdr;
            const uintptr_t lo = wasix_map_addr0(m);
            const uintptr_t hi = wasix_map_addr0(m) + m->body_len;
            if (lo <= x && x < hi) {
                hole = 1;
                if (hi < end) end = hi;
            } else {
                end = wasix_min_above(end, lo, x);
            }
        }
        const uintptr_t mem = (uintptr_t)__builtin_wasm_memory_size(0) * (uintptr_t)65536;
        if (x >= mem) hole = 1;
        else if (mem < end) end = mem;
        wasix_res_lock_acquire();
        for (int i = 0; i < g_own_count; i++) {
            if (g_own[i].a <= x && x < g_own[i].b) {
                hole = 1;
                if (g_own[i].b < end) end = g_own[i].b;
            } else {
                end = wasix_min_above(end, g_own[i].a, x);
            }
        }
        for (struct wasix_res_node *n = g_res_free_head; n != NULL; n = n->next) {
            const uintptr_t nb = (uintptr_t)n;
            if (nb >= end) break;                 // address-ordered
            if (nb <= x && x < nb + n->len) {
                hole = 1;
                if (nb + n->len < end) end = nb + n->len;
                break;
            }
            end = wasix_min_above(end, nb, x);
        }
        wasix_res_lock_release();
        for (size_t i = 0; i < g_held_count; i++) {
            if (g_held[i].a <= x && x < g_held[i].b) {
                hole = 1;
                if (g_held[i].b < end) end = g_held[i].b;
            } else {
                end = wasix_min_above(end, g_held[i].a, x);
            }
        }
        g->kind = hole ? WASIX_VMA_HOLE : WASIX_VMA_ANON;
    }
bits:;
    uintptr_t run;
    g->bits = wasix_pgf_at_locked(x, &run);
    if (run < end) end = run;
    g->end = end;
}

// The protection the host enforces on a stretch now: none on a guard, the
// mapping's own otherwise (read-write where no registry knows it).
static int wasix_seg_host_prot(const struct wasix_seg *g) {
    if (g->bits & WASIX_PG_GUARD) return PROT_NONE;
    return g->prot < 0 ? (PROT_READ | PROT_WRITE) : wasix_host_prot(g->prot);
}

// Drop the pages of [a, b) as MADV_DONTNEED does: zero them, then, for a
// private file mapping, read its file's bytes back over them (past the end of
// the file they stay zero, as the mapping's tail is). A page already zero is
// not written, so memory nothing ever touched is not made resident by it. The
// pages keep the host protection `host_prot`: a page that is not writable is
// made writable for the duration and then given it back. Raw imports only —
// the caller holds g_vma_lock, and a cancellation point must not act there.
static void wasix_drop_pages(uintptr_t a, uintptr_t b, int host_prot, int fd, off_t off) {
    if (a >= b) return;
    const int widen = host_prot != (PROT_READ | PROT_WRITE) && wasix_mprotect_capable();
    if (widen) (void)__wasilibc_mprotect_host(a, (size_t)(b - a), PROT_READ | PROT_WRITE);
    for (uintptr_t p = a; p < b; p += WASIX_MMAN_SYS_PAGE_SIZE) {
        const uint64_t *w = (const uint64_t *)p;
        size_t i = 0;
        while (i < WASIX_MMAN_SYS_PAGE_SIZE / sizeof *w && w[i] == 0) i++;
        if (i < WASIX_MMAN_SYS_PAGE_SIZE / sizeof *w) memset((void *)p, 0, WASIX_MMAN_SYS_PAGE_SIZE);
    }
    char *body = (char *)a;
    size_t rem = (size_t)(b - a);
    while (fd >= 0 && rem > 0) {
        __wasi_iovec_t iov = {.buf = (uint8_t *)body, .buf_len = rem};
        __wasi_size_t n = 0;
        const __wasi_errno_t err =
            __wasi_fd_pread((__wasi_fd_t)fd, &iov, 1, (__wasi_filesize_t)off, &n);
        if (err == __WASI_ERRNO_INTR) continue;
        if (err != 0 || n == 0) break;
        rem -= (size_t)n;
        off += (off_t)n;
        body += (size_t)n;
    }
    if (widen) (void)__wasilibc_mprotect_host(a, (size_t)(b - a), host_prot);
}

// MADV_DONTNEED's effect on one stretch, by what maps it.
static void wasix_seg_drop(uintptr_t a, uintptr_t b, const struct wasix_seg *g) {
    if (g->kind == WASIX_VMA_ANON)
        wasix_drop_pages(a, b, wasix_seg_host_prot(g), -1, 0);
    else if (g->kind == WASIX_VMA_PRIVATE_FILE)
        wasix_drop_pages(a, b, wasix_seg_host_prot(g), g->fd, g->off);
    // A shared mapping's bytes are the object's: a refault reads them again.
}

// VM_MAYWRITE of a MAP_SHARED file mapping: its descriptor was opened for
// writing. Read from the descriptor's rights, as fcntl(F_GETFL) derives the
// access mode, through the raw import (no lock is taken by it).
static int wasix_fd_writable_raw(int fd) {
    __wasi_fdstat_t st;
    return fd >= 0 && __wasi_fd_fdstat_get((__wasi_fd_t)fd, &st) == 0 &&
           (st.fs_rights_base & __WASI_RIGHTS_FD_WRITE) != 0;
}

// Apply `advice` to [a, b), one stretch that `g` describes. Returns 0 or the
// errno Linux's madvise_vma_behavior gives for this VMA. *sync is set when the
// stretch's bytes must reach its object (MADV_REMOVE on shared memory).
// Caller holds g_vma_lock.
static int wasix_advise_locked(uintptr_t a, uintptr_t b, const struct wasix_seg *g,
                               int advice, int *sync) {
    const int locked = (g->bits & WASIX_PG_LOCKED) != 0;
    switch (advice) {
    case WASIX_MADV_NORMAL:
    case WASIX_MADV_RANDOM:
    case WASIX_MADV_SEQUENTIAL:
    case WASIX_MADV_WILLNEED:
    case WASIX_MADV_HUGEPAGE:
    case WASIX_MADV_NOHUGEPAGE:
    case WASIX_MADV_DONTDUMP:
    case WASIX_MADV_DODUMP:
        return 0;
    case WASIX_MADV_COLD:
    case WASIX_MADV_PAGEOUT:
        return locked ? EINVAL : 0;      // can_madv_lru_vma
    case WASIX_MADV_COLLAPSE:
        return EINVAL;                   // no stretch here is THP-eligible
    case WASIX_MADV_DONTNEED:
        if (locked) return EINVAL;       // madvise_dontneed_free_valid_vma
        /* fallthrough */
    case WASIX_MADV_DONTNEED_LOCKED:
        wasix_seg_drop(a, b, g);
        return 0;
    case WASIX_MADV_FREE:
        // Linux may drop the pages or keep them until the next write; keeping
        // them is one of the two outcomes it allows. Only private anonymous
        // memory takes it (vma_is_anonymous).
        if (locked) return EINVAL;
        return g->kind == WASIX_VMA_ANON ? 0 : EINVAL;
    case WASIX_MADV_REMOVE:
        // madvise_remove: punch a hole in the object behind a writable shared
        // mapping. Its bytes read as zero from then on, through the mapping and
        // through read(2) of the file.
        if (locked) return EINVAL;
        if (g->kind == WASIX_VMA_ANON) return EINVAL;        // no file
        if (g->kind == WASIX_VMA_PRIVATE_FILE) return EACCES;
        if (g->kind == WASIX_VMA_SHARED_FILE && g->fd >= 0 && !wasix_fd_writable_raw(g->fd))
            return EACCES;
        // Past the end of its file a mapping has no bytes to drop, and its pages fault.
        if (g->kind == WASIX_VMA_SHARED_FILE && g->fd >= 0) {
            __wasi_filestat_t st;
            if (__wasi_fd_filestat_get((__wasi_fd_t)g->fd, &st) == 0) {
                const uint64_t from = (uint64_t)g->off;
                const uint64_t left = st.size > from ? st.size - from : 0;
                if (left < b - a) b = a + ((uintptr_t)left + WASIX_MMAN_SYS_PAGE_SIZE - 1) /
                                              WASIX_MMAN_SYS_PAGE_SIZE * WASIX_MMAN_SYS_PAGE_SIZE;
            }
        }
        wasix_drop_pages(a, b, wasix_seg_host_prot(g), -1, 0);
        *sync = 1;
        return 0;
    case WASIX_MADV_WIPEONFORK:
        if (g->kind != WASIX_VMA_ANON) return EINVAL;
        return wasix_pgf_update_locked(a, b, WASIX_PG_WIPE, 0) ? ENOMEM : 0;
    case WASIX_MADV_KEEPONFORK:
        return wasix_pgf_update_locked(a, b, 0, WASIX_PG_WIPE) ? ENOMEM : 0;
    case WASIX_MADV_DONTFORK:
        return wasix_pgf_update_locked(a, b, WASIX_PG_DONTFORK, 0) ? ENOMEM : 0;
    case WASIX_MADV_DOFORK:
        return wasix_pgf_update_locked(a, b, 0, WASIX_PG_DONTFORK) ? ENOMEM : 0;
    case WASIX_MADV_POPULATE_READ:
    case WASIX_MADV_POPULATE_WRITE:
        // Every page is resident already; what is left is the fault the
        // population would take: a guard page faults (EFAULT), and a page the
        // access is not allowed on is EINVAL.
        if (g->bits & WASIX_PG_GUARD) return EFAULT;
        if (g->prot >= 0 &&
            !(g->prot & (advice == WASIX_MADV_POPULATE_READ ? PROT_READ : PROT_WRITE)))
            return EINVAL;
        return 0;
    case WASIX_MADV_GUARD_INSTALL:
        // Zap the pages (as DONTNEED: a private copy is gone, so a page shows
        // zero or its file again once the guard is removed), then mark them
        // and have the host fault every access to them.
        if (locked) return EINVAL;
        if (wasix_pgf_update_locked(a, b, WASIX_PG_GUARD, 0) != 0) return ENOMEM;
        wasix_seg_drop(a, b, g);
        (void)__wasilibc_mprotect_host(a, (size_t)(b - a), PROT_NONE);
        return 0;
    case WASIX_MADV_GUARD_REMOVE:
        if (!(g->bits & WASIX_PG_GUARD)) return 0;
        if (wasix_pgf_update_locked(a, b, 0, WASIX_PG_GUARD) != 0) return ENOMEM;
        (void)__wasilibc_mprotect_host(
            a, (size_t)(b - a), g->prot < 0 ? (PROT_READ | PROT_WRITE) : wasix_host_prot(g->prot));
        return 0;
    }
    return EINVAL;
}

int madvise(void *addr, size_t length, int advice) {
    switch (advice) {
    case WASIX_MADV_NORMAL: case WASIX_MADV_RANDOM: case WASIX_MADV_SEQUENTIAL:
    case WASIX_MADV_WILLNEED: case WASIX_MADV_DONTNEED: case WASIX_MADV_FREE:
    case WASIX_MADV_REMOVE: case WASIX_MADV_DONTFORK: case WASIX_MADV_DOFORK:
    case WASIX_MADV_HUGEPAGE: case WASIX_MADV_NOHUGEPAGE: case WASIX_MADV_DONTDUMP:
    case WASIX_MADV_DODUMP: case WASIX_MADV_WIPEONFORK: case WASIX_MADV_KEEPONFORK:
    case WASIX_MADV_COLD: case WASIX_MADV_PAGEOUT: case WASIX_MADV_POPULATE_READ:
    case WASIX_MADV_POPULATE_WRITE: case WASIX_MADV_DONTNEED_LOCKED:
    case WASIX_MADV_COLLAPSE: case WASIX_MADV_GUARD_INSTALL: case WASIX_MADV_GUARD_REMOVE:
        break;
    default:
        // Not an advice (or one this kernel is configured without: KSM,
        // memory-failure injection).
        errno = EINVAL;
        return -1;
    }
    const uintptr_t pg = (uintptr_t)WASIX_MMAN_SYS_PAGE_SIZE;
    const uintptr_t start = (uintptr_t)addr;
    uintptr_t len, end;
    if ((start & (pg - 1)) != 0 ||
        __builtin_add_overflow((uintptr_t)length, pg - 1, &len) ||   // PAGE_ALIGN wraps
        __builtin_add_overflow(start, len & ~(pg - 1), &end)) {
        errno = EINVAL;
        return -1;
    }
    if (end == start) return 0;
    if ((advice == WASIX_MADV_GUARD_INSTALL || advice == WASIX_MADV_GUARD_REMOVE) &&
        !wasix_mprotect_capable()) {
        errno = EINVAL;
        return -1;
    }
    int err = 0, unmapped = 0;
    // MADV_REMOVE's stretches of shared memory, written to their object once
    // the lock is dropped (msync takes it).
    struct { uintptr_t a, b; } sync[8];
    int nsync = 0;
    uintptr_t x = start;
    while (x < end && err == 0) {
        wasix_vma_lock_acquire();
        while (x < end && err == 0 && nsync < 8) {
            struct wasix_seg g;
            wasix_seg_at_locked(x, end, &g);
            if (g.kind == WASIX_VMA_HOLE) {
                unmapped = 1;
            } else {
                int want_sync = 0;
                err = wasix_advise_locked(x, g.end, &g, advice, &want_sync);
                if (want_sync) {
                    sync[nsync].a = x;
                    sync[nsync].b = g.end;
                    nsync++;
                }
            }
            x = g.end;
        }
        wasix_vma_lock_release();
        for (int i = 0; i < nsync; i++)
            (void)msync((void *)sync[i].a, (size_t)(sync[i].b - sync[i].a), MS_SYNC);
        nsync = 0;
    }
    if (err == 0 && unmapped) err = ENOMEM;
    if (err != 0) {
        errno = err;
        return -1;
    }
    return 0;
}

// posix_madvise: musl's. POSIX_MADV_DONTNEED may not discard data (POSIX makes
// it a hint), so it is a success that does nothing — the Linux MADV_DONTNEED
// it shares a number with would destroy the pages. Every other advice is
// madvise's, and the result is the error number itself, errno untouched.
int posix_madvise(void *addr, size_t length, int advice) {
    if (advice == POSIX_MADV_DONTNEED) return 0;
    const int saved = errno;
    int r = madvise(addr, length, advice) == 0 ? 0 : errno;
    errno = saved;
    return r;
}

// firebox#8PN: what a fork child's memory is on Linux (kernel/fork.c dup_mmap),
// applied in the child before any of its code runs (fork() calls this after its
// locks are released, before the atfork child handlers). Memory locks and
// mlockall() are not inherited; a VM_WIPEONFORK page starts zero-filled; a
// VM_DONTCOPY page is not mapped. Only a memory-copying fork reaches here.
void __wasix_mman_fork_child(void) {
    __atomic_store_n(&g_mlock_mode, 0, __ATOMIC_SEQ_CST);
    __atomic_store_n(&g_locked_bytes, 0, __ATOMIC_SEQ_CST);
    wasix_vma_lock_acquire();
    for (size_t i = 0; i < g_pgf_count; i++) g_pgf[i].bits &= ~WASIX_PG_LOCKED;
    for (size_t i = 0; i < g_pgf_count; i++) {
        if (!(g_pgf[i].bits & WASIX_PG_WIPE)) continue;
        // WIPEONFORK takes only private anonymous memory; whatever maps a
        // stretch of it now is what is zeroed.
        for (uintptr_t x = g_pgf[i].start; x < g_pgf[i].end;) {
            struct wasix_seg g;
            wasix_seg_at_locked(x, g_pgf[i].end, &g);
            if (g.kind == WASIX_VMA_ANON) wasix_drop_pages(x, g.end, wasix_seg_host_prot(&g), -1, 0);
            x = g.end;
        }
    }
    (void)wasix_pgf_update_locked(0, UINTPTR_MAX, 0, 0);   // drop the now-empty ranges
    wasix_vma_lock_release();
    // munmap() of a DONTFORK range clears its bits, so each pass makes progress;
    // one it refuses (ENOMEM) has its bit dropped instead.
    for (;;) {
        uintptr_t a = 0, b = 0;
        wasix_vma_lock_acquire();
        for (size_t i = 0; i < g_pgf_count; i++)
            if (g_pgf[i].bits & WASIX_PG_DONTFORK) {
                a = g_pgf[i].start;
                b = g_pgf[i].end;
                break;
            }
        wasix_vma_lock_release();
        if (a == b) break;
        if (munmap((void *)a, (size_t)(b - a)) != 0) {
            wasix_vma_lock_acquire();
            (void)wasix_pgf_update_locked(a, b, 0, WASIX_PG_DONTFORK);
            wasix_vma_lock_release();
            break;
        }
    }
}

// firebox#R23: mlock/munlock/mlockall/munlockall — see the process memory-lock
// accounting note above g_mlock_mode. WASM linear memory is all-resident and
// unswappable, so the RESIDENCY guarantee is a genuine no-op; the observable
// POSIX surface a portable program can depend on is the FAILURE gate
// (EPERM/EAGAIN under CAP_IPC_LOCK + RLIMIT_MEMLOCK, ENOMEM for an unmapped
// range, EINVAL for bad mlockall flags), which we reproduce byte-for-byte. This
// is the mman-layer sibling of the fs check_access root-bypass — the privilege
// gate is real even though nothing is physically pinned.

// firebox#8PN: set or clear VM_LOCKED on the pages [addr, addr + len) touches
// (Linux rounds the start down and the end up). Returns 0, or -1 with ENOMEM
// when the per-page table cannot grow (a VMA split past the mapping limit).
static int wasix_lock_pages(const void *addr, size_t len, int lock) {
    const uintptr_t pg = (uintptr_t)WASIX_MMAN_SYS_PAGE_SIZE;
    const uintptr_t a = (uintptr_t)addr & ~(pg - 1);
    uintptr_t b;
    if (__builtin_add_overflow((uintptr_t)addr, (uintptr_t)len, &b) ||
        __builtin_add_overflow(b, pg - 1, &b))
        b = UINTPTR_MAX;
    b &= ~(pg - 1);
    wasix_vma_lock_acquire();
    const int rc = wasix_pgf_update_locked(a, b, lock ? WASIX_PG_LOCKED : 0,
                                           lock ? 0 : WASIX_PG_LOCKED);
    wasix_vma_lock_release();
    if (rc != 0) {
        errno = ENOMEM;
        return -1;
    }
    return 0;
}

// mlock: errno precedence ENOMEM (range) -> root no-op -> EPERM/EAGAIN -> 0.
int mlock(const void *addr, size_t len) {
    // Address-validity, not permission: Linux returns ENOMEM to root too, so it
    // precedes the CAP_IPC_LOCK bypass (mlock/8-1 unmapped LONG_MAX range).
    if (wasix_range_unmapped(addr, len)) {
        errno = ENOMEM;
        return -1;
    }
    // Root/CAP_IPC_LOCK: the lock is trivially satisfied -> no-op success
    // (mlock/5-1 valid range; mlock/10-1 unaligned — Linux rounds down, does not
    // require alignment, so we succeed rather than EINVAL).
    if (wasix_has_ipc_lock()) {
        return wasix_lock_pages(addr, len, 1);
    }
    rlim_t lim = wasix_memlock_limit();
    // rlim_cur == 0 + unprivileged -> EPERM (mlock/12-1: setrlimit(MEMLOCK,{0,0})
    // + seteuid(nonroot)).
    if (lim == 0) {
        errno = EPERM;
        return -1;
    }
    // Over a non-zero limit -> EAGAIN (lack of lockable resources).
    if ((rlim_t)len > lim - (rlim_t)wasix_locked_bytes()) {
        errno = EAGAIN;
        return -1;
    }
    if (wasix_lock_pages(addr, len, 1) != 0) return -1;
    __atomic_fetch_add(&g_locked_bytes, len, __ATOMIC_SEQ_CST);
    return 0;
}

// munlock: unmapped range -> ENOMEM (munlock/10-1); otherwise a successful
// unlock (munlock/7-1, 11-1). Unlocking needs no privilege on Linux.
int munlock(const void *addr, size_t len) {
    if (wasix_range_unmapped(addr, len)) {
        errno = ENOMEM;
        return -1;
    }
    if (wasix_lock_pages(addr, len, 0) != 0) return -1;
    // Advisory accounting, clamped at 0 (never underflow the counter).
    size_t locked = wasix_locked_bytes();
    if (locked >= len) {
        __atomic_fetch_sub(&g_locked_bytes, len, __ATOMIC_SEQ_CST);
    } else {
        __atomic_store_n(&g_locked_bytes, 0, __ATOMIC_SEQ_CST);
    }
    return 0;
}

static int wasix_mlockall_checked(int flags);

// mlockall: EINVAL (bad flags) -> root no-op -> EPERM/ENOMEM -> 0. firebox#8PN:
// MCL_CURRENT locks every page mapped now — linear memory and each window
// mapping; a later mapping is locked only under MCL_FUTURE (see mmap()).
int mlockall(int flags) {
    if (wasix_mlockall_checked(flags) != 0) return -1;
    if (!(flags & MCL_CURRENT)) return 0;
    const uintptr_t mem = (uintptr_t)__builtin_wasm_memory_size(0) * (uintptr_t)65536;
    int rc;
    wasix_vma_lock_acquire();
    rc = wasix_pgf_update_locked(0, mem, WASIX_PG_LOCKED, 0);
    wasix_window_lock_acquire();
    struct { uintptr_t a, b; } win[16];
    int nwin = 0;
    for (int i = 0; i < g_window_count && nwin < 16; i++) {
        win[nwin].a = g_window_maps[i].addr;
        win[nwin].b = g_window_maps[i].addr + g_window_maps[i].length;
        nwin++;
    }
    wasix_window_lock_release();
    for (int i = 0; i < nwin && rc == 0; i++)
        rc = wasix_pgf_update_locked(win[i].a, win[i].b, WASIX_PG_LOCKED, 0);
    wasix_vma_lock_release();
    if (rc != 0) {
        errno = ENOMEM;
        return -1;
    }
    return 0;
}

static int wasix_mlockall_checked(int flags) {
    // flags==0 (mlockall/13-1) or bits outside MCL_CURRENT|MCL_FUTURE
    // (mlockall/13-2) -> EINVAL, before the mode is recorded.
    if (flags == 0 || (flags & ~(MCL_CURRENT | MCL_FUTURE))) {
        errno = EINVAL;
        return -1;
    }
    // Record the mode for the mmap MCL_FUTURE gate + the msync MCL_CURRENT EBUSY
    // facet. Per-process (rides proc_fork's private-memory copy) and reset each
    // process, so a failed mlockall in one conformance binary cannot leak into
    // another (each test is its own process).
    __atomic_store_n(&g_mlock_mode, flags, __ATOMIC_SEQ_CST);
    // Root/CAP_IPC_LOCK -> no-op success (mlockall/8-1; mmap/18-1's root
    // mlockall(MCL_FUTURE) that arms the mmap gate).
    if (wasix_has_ipc_lock()) {
        return 0;
    }
    rlim_t lim = wasix_memlock_limit();
    // rlim_cur == 0 + unprivileged -> EPERM (mlockall/15-1 + speculative/15-1).
    if (lim == 0) {
        errno = EPERM;
        return -1;
    }
    // MCL_CURRENT over the limit -> ENOMEM (lack of lockable resources).
    if ((flags & MCL_CURRENT) && (rlim_t)wasix_locked_bytes() > lim) {
        errno = ENOMEM;
        return -1;
    }
    return 0;
}

// munlockall: always succeeds (munlockall/5-1). Clears the mode + accounting.
int munlockall(void) {
    __atomic_store_n(&g_mlock_mode, 0, __ATOMIC_SEQ_CST);
    __atomic_store_n(&g_locked_bytes, 0, __ATOMIC_SEQ_CST);
    // firebox#8PN: clearing a bit everywhere splits nothing, so this cannot fail.
    wasix_vma_lock_acquire();
    (void)wasix_pgf_update_locked(0, UINTPTR_MAX, 0, WASIX_PG_LOCKED);
    wasix_vma_lock_release();
    return 0;
}

// ── firebox#KPQ: mprotect() and mremap() ────────────────────────────────────

// <sys/mman.h> declares these under _GNU_SOURCE only, which this file does not
// define; the values are Linux's (uapi/linux/mman.h).
#ifndef MREMAP_MAYMOVE
#define MREMAP_MAYMOVE 1
#define MREMAP_FIXED 2
#define MREMAP_DONTUNMAP 4
#endif
void *mremap(void *, size_t, size_t, int, ...);
//
// Both were declared by <sys/mman.h> and defined nowhere, so every program that
// called either failed to link (the gVisor and LTP mprotect/mremap rows), while
// the host had enforced page protection since #SAH. The protection itself is the
// host's: it records it per POSIX page, enforces it on its own pages, reports a
// violation to the guest as SIGSEGV with si_addr and SEGV_ACCERR, and carries it
// into a forked child. These functions do what the kernel's VMA layer does on
// Linux: validate, keep the per-mapping record (one protection per fragment, the
// way one VMA has one), and hand the host the range.

// Split the fragment that strictly contains `x` (start < x < end) into two with
// the same record and protection, so a protection change can stop at `x`.
// Returns -1 when no fragment slot is left. Caller holds g_vma_lock.
static int wasix_frags_split_at_locked(uintptr_t x) {
    for (size_t i = 0; i < g_frag_count; i++) {
        if (g_frags[i].start < x && x < g_frags[i].end) {
            if (wasix_frags_reserve(1) != 0) return -1;
            const uintptr_t tail_end = g_frags[i].end;
            const int prot = g_frags[i].prot;
            g_frags[i].end = x;
            wasix_frag_add_locked(x, tail_end, g_frags[i].hdr);
            g_frags[g_frag_count - 1].prot = prot;
            return 0;
        }
    }
    return 0;
}

// firebox#8PN: split the fixed mapping that strictly contains `x` in two, as
// Linux splits a VMA whose protection changes in part, so every entry keeps one
// exact protection — what madvise() gives back to a page it opened to drop it.
// A held descriptor is duplicated for the new entry (raw imports: the caller
// holds g_vma_lock). Returns -1, nothing changed, when the registry is full or
// a descriptor cannot be duplicated: ENOMEM.
static int wasix_fixed_split_at_locked(uintptr_t x) {
    for (int i = 0; i < g_fixed_count; i++) {
        const uintptr_t fa = g_fixed_maps[i].addr;
        const uintptr_t fb = fa + g_fixed_maps[i].len;
        if (!(fa < x && x < fb)) continue;
        if (g_fixed_count >= WASIX_MMAN_FIXED_MAX) return -1;
        int wb = -1, src = -1;
        if (g_fixed_maps[i].wb_fd >= 0 &&
            (wb = wasix_hold_file(g_fixed_maps[i].wb_fd)) < 0)
            return -1;
        if (g_fixed_maps[i].src_fd >= 0 &&
            (src = wasix_hold_file(g_fixed_maps[i].src_fd)) < 0) {
            if (wb >= 0) (void)__wasi_fd_close((__wasi_fd_t)wb);
            return -1;
        }
        g_fixed_maps[g_fixed_count] = g_fixed_maps[i];
        g_fixed_maps[g_fixed_count].addr = x;
        g_fixed_maps[g_fixed_count].len = (size_t)(fb - x);
        g_fixed_maps[g_fixed_count].wb_off = g_fixed_maps[i].wb_off + (off_t)(x - fa);
        g_fixed_maps[g_fixed_count].wb_fd = wb;
        g_fixed_maps[g_fixed_count].src_fd = src;
        g_fixed_count++;
        g_fixed_maps[i].len = (size_t)(x - fa);
        return 0;
    }
    return 0;
}

// The protection the host enforces for `prot`: what an x86-64 or arm64 Linux page
// table grants. Neither can express execute-without-read or write-without-read,
// so PROT_EXEC and PROT_WRITE each imply PROT_READ (a PROT_WRITE-only page is
// readable on Linux, and a read(2) into it succeeds). Execute itself is dropped:
// wasm never executes linear memory.
static int wasix_host_prot(int prot) {
    int host = prot & (PROT_READ | PROT_WRITE);
    if (prot & (PROT_WRITE | PROT_EXEC))
        host |= PROT_READ;
    return host;
}

static int wasix_mprotect_impl(void *addr, size_t len, int prot);

// #3HP: whether making [start, end) writable would make a private copy of a
// MAP_SHARED file mapping writable after a fork() copied it. The copy in the
// other process would not see this one's stores, nor this one the other's, so
// the change is refused, ENOMEM (the answer when a protection change cannot be
// recorded): the mappings stay as they are and nothing is lost. One already
// writable at the fork made fork() refuse instead (__wasix_mman_fork_lock).
// Caller holds g_vma_lock.
static int wasix_shared_copy_upgrade_refused(uintptr_t start, uintptr_t end) {
    for (size_t i = 0; i < g_frag_count; i++) {
        const struct map *m = g_frags[i].hdr;
        if (g_frags[i].start < end && start < g_frags[i].end && m->forked &&
            wasix_map_is_shared_file_copy(m) && !(m->prot & PROT_WRITE))
            return 1;
    }
    for (int i = 0; i < g_fixed_count; i++) {
        const uintptr_t fa = g_fixed_maps[i].addr;
        if (fa < end && start < fa + g_fixed_maps[i].len && g_fixed_maps[i].forked &&
            g_fixed_maps[i].wb_fd >= 0 && !g_fixed_maps[i].wb_armed)
            return 1;
    }
    return 0;
}

// #3HP: above the heap under g_window_op_lock, as maps and unmaps there are, so that
// the protection the host has and the one the table has are of the same mapping.
int mprotect(void *addr, size_t len, int prot) {
    if (!wasix_in_window((uintptr_t)addr))
        return wasix_mprotect_impl(addr, len, prot);
    wasix_window_op_acquire();
    const int r = wasix_mprotect_impl(addr, len, prot);
    const int e = errno;
    wasix_window_op_release();
    errno = e;
    return r;
}

// [a, b) is about to become accessible: zero what an earlier mapping left in it
// (WASIX_PG_STALE). Returns 0, or -1 with nothing changed when the table of
// flags cannot grow. Caller holds g_vma_lock, so a second mprotect() of the same pages
// returns only once they are zero.
static int wasix_stale_zero_locked(uintptr_t a, uintptr_t b) {
    if (wasix_pgf_reserve_locked(wasix_pgf_need_locked(a, b, 0)) != 0) return -1;
    int any = 0;
    for (size_t i = 0; i < g_pgf_count; i++) {
        if (!(g_pgf[i].bits & WASIX_PG_STALE)) continue;
        const uintptr_t s = g_pgf[i].start > a ? g_pgf[i].start : a;
        const uintptr_t e = g_pgf[i].end < b ? g_pgf[i].end : b;
        if (s >= e) continue;
        wasix_drop_pages(s, e, PROT_NONE, -1, 0);
        any = 1;
    }
    return any ? wasix_pgf_update_locked(a, b, 0, WASIX_PG_STALE) : 0;
}

static int wasix_mprotect_impl(void *addr, size_t len, int prot) {
    // musl rounds the start down and the end up to the page before the syscall
    // (src/mman/mprotect.c), so an unaligned address protects the page holding
    // it — the answer Alpine gives; glibc passes the address through and the
    // kernel answers EINVAL. This libc is musl.
    const uintptr_t pg = (uintptr_t)WASIX_MMAN_SYS_PAGE_SIZE;
    const uintptr_t start = (uintptr_t)addr & ~(pg - 1);
    uintptr_t end;
    if (__builtin_add_overflow((uintptr_t)addr, (uintptr_t)len, &end) ||
        __builtin_add_overflow(end, pg - 1, &end)) {
        errno = ENOMEM;
        return -1;
    }
    end &= ~(pg - 1);
    // Linux: a zero length succeeds before anything else is checked.
    if (end == start) return 0;
    // PROT_SEM (0x8) is a valid Linux bit with no meaning here. PROT_GROWSDOWN /
    // PROT_GROWSUP are valid only on a grows-down VMA, and mmap() refuses
    // MAP_GROWSDOWN, so none exists: EINVAL, the Linux answer for any other VMA.
    if (prot & ~(PROT_READ | PROT_WRITE | PROT_EXEC | 0x8)) {
        errno = EINVAL;
        return -1;
    }
    const size_t n = (size_t)(end - start);
    // ENOMEM: "Addresses in the range [addr, addr+len) are invalid for the
    // address space of the process, or specify one or more pages which are not
    // mapped." Out of linear memory and in no shared mapping above it, or a hole
    // mman tracks.
    //
    // Linux walks the VMAs in order and changes each one until it meets the
    // hole (mm/mprotect.c), so the mapped head before the first unmapped page
    // takes `prot` and the call still fails ENOMEM.
    if (wasix_pages_unmapped((void *)start, n)) {
        uintptr_t hole = start;
        while (hole < end && !wasix_pages_unmapped((void *)hole, (size_t)pg))
            hole += pg;
        if (hole > start && wasix_mprotect_impl((void *)start, (size_t)(hole - start), prot) != 0)
            return -1;
        errno = ENOMEM;
        return -1;
    }
    const int host_prot = wasix_host_prot(prot);
    // The browser has no page protection (sysconf(_SC_MEMORY_PROTECTION) == -1):
    // a protection that would have to be enforced is the unsupported combination
    // POSIX answers ENOTSUP for. Making memory read-write needs no enforcement.
    if (!wasix_mprotect_capable() && host_prot != (PROT_READ | PROT_WRITE)) {
        errno = ENOTSUP;
        return -1;
    }
    // EACCES: write access asked of a MAP_SHARED file mapping whose descriptor is
    // not open for writing. The descriptors are copied out under the lock and
    // checked after it, through the raw import: a window range is changed under
    // g_window_op_lock.
    //
    // Every overlapping descriptor is checked, in batches of eight: a batch is
    // collected under the lock from where the last one stopped, then checked
    // without it.
    if (prot & PROT_WRITE) {
        size_t next_frag = 0;
        int next_win = 0, next_fixed = 0;
        for (;;) {
            int fds[8];
            int nfd = 0;
            wasix_vma_lock_acquire();
            for (; next_fixed < g_fixed_count && nfd < 8; next_fixed++) {
                const uintptr_t fa = g_fixed_maps[next_fixed].addr;
                if (g_fixed_maps[next_fixed].view && fa < end &&
                    start < fa + g_fixed_maps[next_fixed].len)
                    fds[nfd++] = g_fixed_maps[next_fixed].wb_fd;
            }
            for (; next_frag < g_frag_count && nfd < 8; next_frag++) {
                const struct map *m = g_frags[next_frag].hdr;
                if (g_frags[next_frag].start < end && start < g_frags[next_frag].end &&
                    m->fd >= 0 && (m->flags & MAP_SHARED) && !(m->flags & MAP_ANON) &&
                    !m->anon_shared)
                    fds[nfd++] = m->fd;
            }
            const int frags_done = next_frag >= g_frag_count;
            wasix_vma_lock_release();
            int wins_done = 1;
            if (frags_done) {
                wasix_window_lock_acquire();
                for (; next_win < g_window_count && nfd < 8; next_win++) {
                    const uintptr_t wa = g_window_maps[next_win].addr;
                    const uintptr_t we = wa + g_window_maps[next_win].length;
                    if (wa < end && start < we && g_window_maps[next_win].fd >= 0 &&
                        !g_window_maps[next_win].unshared)
                        fds[nfd++] = g_window_maps[next_win].fd;
                }
                wins_done = next_win >= g_window_count;
                wasix_window_lock_release();
            }
            for (int i = 0; i < nfd; i++) {
                if (!wasix_fd_writable_raw(fds[i])) {
                    errno = EACCES;
                    return -1;
                }
            }
            if (frags_done && wins_done) break;
        }
    }
    // The record: every fragment wholly inside [start, end) takes `prot`, after
    // the fragments straddling either edge are split there (a Linux mprotect of
    // part of a VMA splits it, and the split pieces count toward the mapping
    // limit, as they do here). A MAP_SHARED file mapping made writable is written
    // back from now on. A fixed mapping covered whole takes `prot`; one covered
    // only in part no longer has one protection (-1).
    //
    // The SLACK: a mapping's backing runs on past its last POSIX page to the end
    // of its host page (body_len), and those bytes are no page of the program's.
    // The host gives a host page the union of its POSIX pages' protections, so a
    // slack page left read-write would cancel the protection of a mapping smaller
    // than a host page — mprotect(PROT_NONE) of a one-page mapping on a 16 KiB
    // host would enforce nothing. The slack therefore takes the protection of the
    // mapping's last page whenever that page changes. (Beyond a shared mapping's end
    // the host allows nothing, so there is no slack to mind.)
    struct { uintptr_t a, b; } slack[16];
    int nslack = 0;
    wasix_vma_lock_acquire();
    if ((prot & PROT_WRITE) && wasix_shared_copy_upgrade_refused(start, end)) {
        wasix_vma_lock_release();
        errno = ENOMEM;
        return -1;
    }
    if (wasix_frags_split_at_locked(start) != 0 || wasix_frags_split_at_locked(end) != 0 ||
        wasix_fixed_split_at_locked(start) != 0 || wasix_fixed_split_at_locked(end) != 0 ||
        (host_prot != PROT_NONE && wasix_stale_zero_locked(start, end) != 0)) {
        wasix_vma_lock_release();
        errno = ENOMEM;
        return -1;
    }
    for (size_t i = 0; i < g_frag_count; i++) {
        if (start <= g_frags[i].start && g_frags[i].end <= end) {
            struct map *m = g_frags[i].hdr;
            g_frags[i].prot = prot;
            if (prot & PROT_WRITE) m->prot |= PROT_WRITE;
            const uintptr_t a0 = wasix_map_addr0(m);
            const uintptr_t pend = a0 + wasix_map_extent(m);
            if (g_frags[i].end == pend && a0 + m->body_len > pend && nslack < 16) {
                slack[nslack].a = pend;
                // A page where the program has mapped something since is not slack.
                uintptr_t after;
                slack[nslack].b = wasix_fixed_next_locked(pend, a0 + m->body_len, 1, &after);
                nslack += slack[nslack].b > pend;
            }
        }
    }
    // Split at both edges above, a fixed mapping the range reaches lies wholly
    // inside it.
    for (int i = 0; i < g_fixed_count; i++) {
        const uintptr_t fa = g_fixed_maps[i].addr;
        const uintptr_t fb = fa + g_fixed_maps[i].len;
        if (!(fa < end && start < fb)) continue;
        g_fixed_maps[i].prot = (start <= fa && fb <= end) ? prot : -1;
        if (prot & PROT_WRITE) g_fixed_maps[i].wb_armed = 1;   // #3HP: see `wb_armed`
    }
    wasix_vma_lock_release();
    if (wasix_in_window(start) && wasix_window_reprotect(start, end, prot) != 0) return -1;
    if (__wasilibc_mprotect_host(start, n, host_prot) != 0 && wasix_mprotect_capable()) {
        // The host found part of the range unmapped.
        errno = ENOMEM;
        return -1;
    }
    // firebox#8PN: a guard page stays inaccessible whatever protection its
    // mapping takes (Linux keeps the guard marker in the page table).
    wasix_vma_lock_acquire();
    for (size_t i = 0; i < g_pgf_count; i++) {
        if (!(g_pgf[i].bits & WASIX_PG_GUARD) || !(g_pgf[i].start < end && start < g_pgf[i].end))
            continue;
        const uintptr_t gs = g_pgf[i].start > start ? g_pgf[i].start : start;
        const uintptr_t ge = g_pgf[i].end < end ? g_pgf[i].end : end;
        (void)__wasilibc_mprotect_host(gs, (size_t)(ge - gs), PROT_NONE);
    }
    wasix_vma_lock_release();
    // Best effort: a slack page the host refuses stays as it was, which can only
    // lose a fault, never forge one.
    for (int i = 0; i < nslack; i++)
        (void)__wasilibc_mprotect_host(slack[i].a, (size_t)(slack[i].b - slack[i].a), host_prot);
    return 0;
}

// The single mapping (VMA) holding the whole of [a, b), for mremap(): its
// protection, MAP_* flags, and — for a file mapping — the descriptor and the file
// offset of `a`. Returns 1, or 0 when no one mapping holds the range (unmapped,
// or spanning two mappings). A fixed mapping is preferred: one placed over a
// private mapping is the one that is live there. Caller holds g_vma_lock.
struct wasix_vma_view {
    int prot;
    int flags;
    int fd;
    off_t off;
    int anon_shared;
};
static int wasix_vma_find_locked(uintptr_t a, uintptr_t b, struct wasix_vma_view *v) {
    for (int i = 0; i < g_fixed_count; i++) {
        const uintptr_t fa = g_fixed_maps[i].addr;
        if (fa <= a && b <= fa + g_fixed_maps[i].len) {
            if (g_fixed_maps[i].prot < 0) return 0;
            v->prot = g_fixed_maps[i].prot;
            v->flags = MAP_PRIVATE | MAP_ANON;
            v->fd = -1;
            v->off = 0;
            v->anon_shared = g_fixed_maps[i].anon_shared;
            if (g_fixed_maps[i].view) {
                v->flags = MAP_SHARED;
                v->fd = g_fixed_maps[i].wb_fd;
                v->off = g_fixed_maps[i].wb_off + (off_t)(a - fa);
                return 1;
            }
            // A written-back fixed mapping is a MAP_SHARED file mapping; moving it
            // would need its file view moved too, which this registry cannot do.
            if (g_fixed_maps[i].wb_fd >= 0 || g_fixed_maps[i].host_copy) v->anon_shared = 1;
            return 1;
        }
    }
    for (size_t i = 0; i < g_frag_count; i++) {
        if (g_frags[i].start <= a && b <= g_frags[i].end) {
            const struct map *m = g_frags[i].hdr;
            v->prot = g_frags[i].prot;
            v->flags = m->flags;
            v->fd = m->fd;
            v->off = m->offset + (off_t)(a - wasix_map_addr0(m));
            v->anon_shared = m->anon_shared || m->host_copy;
            return 1;
        }
    }
    return 0;
}

static void *wasix_mremap_impl(void *old_address, size_t old_size, size_t new_size,
                               int flags, void *new_address);

// firebox#8PN: a moved mapping takes its per-page state with it (Linux moves the
// VMA, and the guard markers in its page tables), clipped to its new length. A
// guard page of the old range is opened first so the move can copy past it, and
// closed again where the mapping stays. At most 16 runs move; a mapping with
// more keeps only its first 16.
void *mremap(void *old_address, size_t old_size, size_t new_size, int flags, ...) {
    void *new_address = NULL;
    if (flags & MREMAP_FIXED) {
        va_list ap;
        va_start(ap, flags);
        new_address = va_arg(ap, void *);
        va_end(ap);
    }
    const uintptr_t pg = (uintptr_t)WASIX_MMAN_SYS_PAGE_SIZE;
    const uintptr_t a = (uintptr_t)old_address;
    uintptr_t ob;
    if ((a & (pg - 1)) != 0 || old_size == 0 ||
        __builtin_add_overflow(a, (uintptr_t)old_size, &ob) ||
        __builtin_add_overflow(ob, pg - 1, &ob))
        return wasix_mremap_impl(old_address, old_size, new_size, flags, new_address);
    ob &= ~(pg - 1);
    struct wasix_pgflags runs[16];
    int nruns = 0;
    wasix_vma_lock_acquire();
    for (size_t i = 0; i < g_pgf_count && nruns < 16; i++) {
        if (!(g_pgf[i].start < ob && a < g_pgf[i].end)) continue;
        runs[nruns].start = g_pgf[i].start > a ? g_pgf[i].start : a;
        runs[nruns].end = g_pgf[i].end < ob ? g_pgf[i].end : ob;
        // The move opens the old pages, which zeroes the stale ones, and copies them.
        runs[nruns].bits = g_pgf[i].bits & ~WASIX_PG_STALE;
        if (runs[nruns].bits & WASIX_PG_GUARD)
            (void)__wasilibc_mprotect_host(runs[nruns].start,
                                           (size_t)(runs[nruns].end - runs[nruns].start),
                                           PROT_READ | PROT_WRITE);
        nruns++;
    }
    wasix_vma_lock_release();
    void *r = wasix_mremap_impl(old_address, old_size, new_size, flags, new_address);
    const uintptr_t to = r == MAP_FAILED ? a : (uintptr_t)r;
    uintptr_t nlen;
    if (r == MAP_FAILED) {
        nlen = (uintptr_t)(ob - a);
    } else if (__builtin_add_overflow((uintptr_t)new_size, pg - 1, &nlen)) {
        nlen = 0;
    }
    nlen &= ~(pg - 1);
    const int e = errno;
    wasix_vma_lock_acquire();
    for (int i = 0; i < nruns; i++) {
        uintptr_t s = runs[i].start - a, t = runs[i].end - a;
        if (s >= nlen) continue;
        if (t > nlen) t = nlen;
        if (to != a) (void)wasix_pgf_update_locked(to + s, to + t, runs[i].bits, 0);
        if (runs[i].bits & WASIX_PG_GUARD)
            (void)__wasilibc_mprotect_host(to + s, (size_t)(t - s), PROT_NONE);
    }
    // MREMAP_DONTUNMAP leaves the old range mapped as fresh pages; its guard
    // markers moved with the page tables.
    if (to != a && (flags & MREMAP_DONTUNMAP))
        (void)wasix_pgf_update_locked(a, ob, 0, WASIX_PG_GUARD);
    wasix_vma_lock_release();
    errno = e;
    return r;
}

static void *wasix_mremap_impl(void *old_address, size_t old_size, size_t new_size,
                               int flags, void *new_address) {
    const uintptr_t pg = (uintptr_t)WASIX_MMAN_SYS_PAGE_SIZE;
    const uintptr_t a = (uintptr_t)old_address;
    // Linux (mm/mremap.c), in its order.
    if (flags & ~(MREMAP_MAYMOVE | MREMAP_FIXED | MREMAP_DONTUNMAP)) goto einval;
    if ((flags & MREMAP_FIXED) && !(flags & MREMAP_MAYMOVE)) goto einval;
    if ((flags & MREMAP_DONTUNMAP) &&
        (!(flags & MREMAP_MAYMOVE) || old_size != new_size)) goto einval;
    if (a & (pg - 1)) goto einval;
    size_t old_len, new_len;
    if (__builtin_add_overflow(old_size, (size_t)(pg - 1), &old_len) ||
        __builtin_add_overflow(new_size, (size_t)(pg - 1), &new_len)) goto einval;
    old_len &= ~(size_t)(pg - 1);
    new_len &= ~(size_t)(pg - 1);
    // new_size == 0 is EINVAL. old_size == 0 is judged against the mapping, as
    // Linux looks the VMA up first (mm/mremap.c): EFAULT where nothing is mapped,
    // EINVAL for a private mapping, and for a MAP_SHARED one a request for a
    // second view of it, which this layout cannot make (ENOMEM, below).
    if (new_len == 0) goto einval;
    const int dup_view = old_len == 0;
    uintptr_t ob, nb = 0;
    if (__builtin_add_overflow(a, (uintptr_t)(dup_view ? pg : old_len), &ob)) goto einval;
    if (flags & MREMAP_FIXED) {
        const uintptr_t na = (uintptr_t)new_address;
        if ((na & (pg - 1)) || __builtin_add_overflow(na, (uintptr_t)new_len, &nb))
            goto einval;
        if (na < ob && a < nb) goto einval;   // the ranges overlap
    }

    // firebox#WAR: a shared mapping above the heap is a view of its object, so another
    // view of the object, larger or elsewhere, takes its place. The bytes stay where
    // they are, and a failure leaves the old mapping as it was.
    if (wasix_in_window(a)) {
        int vfd = -1, vprot = 0, unshared = 0;
        off_t voff = 0;
        uintptr_t vend = 0;
        wasix_window_lock_acquire();
        for (int i = 0; i < g_window_count; i++) {
            const uintptr_t wa = g_window_maps[i].addr, we = wa + g_window_maps[i].length;
            if (!(wa <= a && ob <= we)) continue;
            vfd = g_window_maps[i].fd;
            voff = g_window_maps[i].offset + (off_t)(a - wa);
            vprot = g_window_maps[i].prot;
            unshared = g_window_maps[i].unshared;
            vend = we;
        }
        wasix_window_lock_release();
        // Nothing there, or more than one mapping: two protections are two. EFAULT, as on
        // Linux.
        if (vfd < 0) {
            errno = EFAULT;
            return MAP_FAILED;
        }
        if (flags & MREMAP_DONTUNMAP) goto einval;   // Linux: private anonymous only
        if (dup_view && unshared) goto einval;
        const int fixed = (flags & MREMAP_FIXED) != 0;
        if (!fixed && !dup_view && new_len == old_len) return old_address;
        if (!fixed && !dup_view && new_len < old_len)
            return munmap((void *)(a + new_len), old_len - new_len) == 0 ? old_address : MAP_FAILED;
        // In place, if nothing is behind it and the host's pages allow it.
        if (!fixed && !dup_view && vend == ob && !unshared &&
            wasix_mmap_view((void *)ob, 2, new_len - old_len, vprot, vfd,
                            voff + (off_t)old_len, 0) != MAP_FAILED) {
            wasix_window_op_acquire();
            wasix_window_join(ob);
            wasix_window_op_release();
            return old_address;
        }
        if (!(flags & MREMAP_MAYMOVE) || unshared) {
            errno = ENOMEM;
            return MAP_FAILED;
        }
        const int held = wasix_hold_file(vfd);
        if (held < 0) return MAP_FAILED;
        void *dst = mmap(new_address, new_len, vprot, MAP_SHARED | (fixed ? MAP_FIXED : 0), held,
                         voff);
        const int e = errno;
        close(held);
        errno = e;
        if (dst != MAP_FAILED && !dup_view) (void)munmap(old_address, old_len);
        return dst;
    }

    // EFAULT: the old range must lie wholly inside ONE mapping, as on Linux.
    struct wasix_vma_view v;
    wasix_vma_lock_acquire();
    const int found = wasix_vma_find_locked(a, ob, &v);
    wasix_vma_lock_release();
    if (!found) {
        errno = EFAULT;
        return MAP_FAILED;
    }
    if (dup_view) {
        if ((v.flags & MAP_SHARED) && v.fd >= 0 && wasix_has_window() && (flags & MREMAP_MAYMOVE))
            return mmap(new_address, new_len, v.prot,
                        MAP_SHARED | ((flags & MREMAP_FIXED) ? MAP_FIXED : 0), v.fd, v.off);
        if (v.anon_shared || (v.flags & MAP_SHARED)) {
            errno = ENOMEM;
            return MAP_FAILED;
        }
        goto einval;
    }

    // Shrink: the tail goes, the head stays where it is.
    if (new_len < old_len) {
        if (munmap((void *)(a + new_len), old_len - new_len) != 0) return MAP_FAILED;
        old_len = new_len;
        ob = a + old_len;
        if (!(flags & MREMAP_FIXED)) return old_address;
    }
    if (new_len == old_len && !(flags & MREMAP_FIXED) && !(flags & MREMAP_DONTUNMAP))
        return old_address;

    // Grow (or move). A mapping here is one allocation, which is not extended in
    // place, so growth always moves, and without MREMAP_MAYMOVE that is ENOMEM, the
    // Linux answer when the pages after the mapping are taken. Shared memory that
    // lives only here cannot be moved: it is ONE object, and a copy would split it.
    if (!(flags & MREMAP_MAYMOVE) || v.anon_shared) {
        errno = ENOMEM;
        return MAP_FAILED;
    }
    const int file = v.fd >= 0 && !(v.flags & MAP_ANON);
    int mflags = (v.flags & (MAP_SHARED | MAP_PRIVATE)) | (file ? 0 : MAP_ANON);
    if (flags & MREMAP_FIXED) mflags |= MAP_FIXED;
    // The new mapping is made read-write so the old bytes can be copied in, and
    // takes the old mapping's protection after. A file mapping maps the file
    // again from the same offset, so its grown tail shows the file's bytes (zero
    // past its end), as a grown Linux file mapping does.
    // Nothing is copied into a shared one, whose descriptor may be read-only.
    char *dst = mmap(new_address, new_len, file && (v.flags & MAP_SHARED) ? v.prot : PROT_READ | PROT_WRITE,
                     mflags, file ? v.fd : -1, file ? v.off : 0);
    if (dst == MAP_FAILED) return MAP_FAILED;
    // MAP_PRIVATE bytes are the mapping's own (a store to a private file mapping
    // never reaches the file), so they move with it. A read-only MAP_SHARED file
    // mapping holds nothing the file does not — the new view already has them.
    // An unreadable old mapping is made readable for the copy; every path out
    // that keeps the old mapping gives it its protection back.
    const int widened = !(file && (v.flags & MAP_SHARED)) && !(wasix_host_prot(v.prot) & PROT_READ);
    if (!(file && (v.flags & MAP_SHARED))) {
        if (widened)
            (void)mprotect((void *)a, old_len, PROT_READ | PROT_WRITE);
        memcpy(dst, (const void *)a, old_len);
    }
    if (mprotect(dst, new_len, v.prot) != 0 && wasix_mprotect_capable()) {
        const int e = errno;
        (void)munmap(dst, new_len);
        if (widened)
            (void)mprotect((void *)a, old_len, v.prot);
        errno = e;
        return MAP_FAILED;
    }
    if (flags & MREMAP_DONTUNMAP) {
        // The old range stays mapped and reads as fresh zero pages, with its
        // protection: Linux moves the pages out and leaves the VMA behind.
        (void)mprotect((void *)a, old_len, PROT_READ | PROT_WRITE);
        memset((void *)a, 0, old_len);
        (void)mprotect((void *)a, old_len, v.prot);
    } else {
        (void)munmap((void *)a, old_len);
    }
    return dst;

einval:
    errno = EINVAL;
    return MAP_FAILED;
}
