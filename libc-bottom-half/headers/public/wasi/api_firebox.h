/*
 * api_firebox.h — Firebox WASIX extension prototypes + constants (firebox#800).
 *
 * Firebox-OWNED (NOT generated). The prototypes for the extension wrappers defined in
 * libc-bottom-half/sources/__wasixlibc_firebox.c, plus the FIFO filetype constant.
 * Extracted from the generated api_wasix.h so a header regen no longer drops them +
 * needs the wasm64 overlay re-applied (firebox#796/#797/#798). Included by the router
 * <wasi/api.h>; safe to include directly (e.g. from flock.c).
 */
#ifndef __wasi_api_firebox_h
#define __wasi_api_firebox_h

/* The base WASI surface (self-contained) supplies __wasi_errno_t / __wasi_fd_t /
 * __WASI_ERRNO_* + pulls <stdint.h>. NOT api_wasix.h — that one is not self-contained
 * (it references base types like __wasi_timestamp_t and relies on api_wasi.h first). */
#include "api_wasi.h"
#include <stddef.h> /* size_t */

#ifdef __cplusplus
extern "C" {
#endif

/* Firebox extension: S_IFIFO filetype (path_mknod). Guarded — the wasm32 generation
 * also defines it; whichever is seen first wins, the other is skipped. */
#ifndef __WASI_FILETYPE_FIFO
#define __WASI_FILETYPE_FIFO (UINT8_C(10))
#endif

/* firebox#VA3 -- socket options the upstream `sock_option` enum has no number
 * for. They ride the EXISTING sock_{set,get}_opt_{flag,size} imports: no import
 * is added, the enum is extended. Numbered from 128 so a future upstream
 * addition (upstream stops at 26) cannot land on one. A runtime that predates
 * these reads an unknown number as NOOP and refuses it. The one table that maps
 * (level, optname) onto them is cloudlibc's sys/socket/sockopt_impl.h; the
 * runtime's copy is `Sockoption` in wasmer's lib/wasi-types. */
#define __WASI_SOCK_OPTION_KEEP_IDLE (UINT8_C(128))
#define __WASI_SOCK_OPTION_KEEP_INTERVAL (UINT8_C(129))
#define __WASI_SOCK_OPTION_KEEP_COUNT (UINT8_C(130))
#define __WASI_SOCK_OPTION_CORK (UINT8_C(131))
#define __WASI_SOCK_OPTION_QUICK_ACK (UINT8_C(132))
#define __WASI_SOCK_OPTION_USER_TIMEOUT (UINT8_C(133))
#define __WASI_SOCK_OPTION_TOS (UINT8_C(134))
#define __WASI_SOCK_OPTION_MULTICAST_IF_V4 (UINT8_C(135))
#define __WASI_SOCK_OPTION_UNICAST_HOPS_V6 (UINT8_C(136))
#define __WASI_SOCK_OPTION_MULTICAST_HOPS_V6 (UINT8_C(137))
#define __WASI_SOCK_OPTION_MULTICAST_IF_V6 (UINT8_C(138))
#define __WASI_SOCK_OPTION_DOMAIN (UINT8_C(139))

/* firebox#VA3 -- the boolean options again, as sock_{set,get}_opt_flag carries
 * them from this libc on. The upstream numbers for the same options are FROZEN
 * on those two imports at what the runtime did before #VA3: setsockopt() before
 * this mint read the pointer instead of the value and so sent TRUE for every
 * flag, "off" included, and static artifacts still carry it. A runtime cannot
 * honour a number that cannot say "off"; these can. sockopt_impl.h sends the
 * upstream number only to a runtime that predates the option table. Retirement
 * of the upstream numbers: firebox#E3T. */
#define __WASI_SOCK_OPTION_FLAG_REUSE_PORT (UINT8_C(140))
#define __WASI_SOCK_OPTION_FLAG_REUSE_ADDR (UINT8_C(141))
#define __WASI_SOCK_OPTION_FLAG_NO_DELAY (UINT8_C(142))
#define __WASI_SOCK_OPTION_FLAG_DONT_ROUTE (UINT8_C(143))
#define __WASI_SOCK_OPTION_FLAG_ONLY_V6 (UINT8_C(144))
#define __WASI_SOCK_OPTION_FLAG_BROADCAST (UINT8_C(145))
#define __WASI_SOCK_OPTION_FLAG_MULTICAST_LOOP_V4 (UINT8_C(146))
#define __WASI_SOCK_OPTION_FLAG_MULTICAST_LOOP_V6 (UINT8_C(147))
#define __WASI_SOCK_OPTION_FLAG_KEEP_ALIVE (UINT8_C(148))
#define __WASI_SOCK_OPTION_FLAG_OOB_INLINE (UINT8_C(149))

/* POSIX permission + advisory-lock extensions (jmfirth/wasmer#firebox-patches). */
__wasi_errno_t __wasix_fd_lock(__wasi_fd_t fd, uint32_t op);
__wasi_errno_t __wasix_fd_lock_range(__wasi_fd_t fd, uint32_t op, uint32_t l_type, uint32_t whence, int64_t start, int64_t len);

/* firebox#KZ0 — F_GETLK conflict readback. `out` is a caller-provided
 * uint64_t out[4] = {l_type, l_pid, l_start, l_len}; l_type is WASIX_F_UNLCK (2)
 * when the range is lockable (no conflict). Closes fork/11-1 (the child must see
 * the parent's F_WRLCK, not F_UNLCK). Additive companion to __wasix_fd_lock_range
 * — the existing fd_lock_range ABI is untouched (Inv-8). */
__wasi_errno_t __wasix_fd_getlk(__wasi_fd_t fd, uint32_t l_type, uint32_t whence, int64_t start, int64_t len, uint64_t *out);

/* firebox#KZ0 — interval-timer (alarm/setitimer) remaining-time readback. `sig`
 * is the WASI signal setitimer armed (REAL→ALRM, VIRTUAL→VTALRM, PROF→PROF).
 * `out` is a caller-provided uint64_t out[4] =
 * {it_value.tv_sec, it_value.tv_usec, it_interval.tv_sec, it_interval.tv_usec}.
 * A disarmed timer (incl. every timer in a freshly forked child) reads all
 * zeros. The host is the single source of truth; the guest tracks no timer
 * state. Closes fork/9-1 (alarm remaining) + fork/13-1 (getitimer in child). */
__wasi_errno_t __wasix_itimer_get(uint32_t sig, uint64_t *out);

__wasi_errno_t __wasix_fd_chmod(__wasi_fd_t fd, uint32_t mode);
__wasi_errno_t __wasix_path_chmod(__wasi_fd_t fd, const char *path, size_t path_len, uint32_t mode);
__wasi_errno_t __wasix_path_lchmod(__wasi_fd_t fd, const char *path, size_t path_len, uint32_t mode);
/* firebox#2E2 — chown(2) family imports (see __wasixlibc_firebox.c). */
__wasi_errno_t __wasix_fd_chown(__wasi_fd_t fd, uint32_t uid, uint32_t gid);
__wasi_errno_t __wasix_path_chown(__wasi_fd_t fd, const char *path, size_t path_len, uint32_t uid, uint32_t gid);
__wasi_errno_t __wasix_path_lchown(__wasi_fd_t fd, const char *path, size_t path_len, uint32_t uid, uint32_t gid);
/* firebox#5T3 — the owner (st_uid/st_gid) REPORT channel: the READ half of chown.
 * WASI's __wasi_filestat_t has no uid/gid, so fstat/stat/lstat/fstatat call these
 * after the standard filestat_get to fill st_uid/st_gid. `owner2` is a
 * caller-provided uint32_t owner2[2] = {uid, gid} (8 bytes). `flags` is the same
 * __wasi_lookupflags_t as __wasi_path_filestat_get (SYMLINK_FOLLOW → stat, cleared
 * → lstat). See __wasixlibc_firebox.c. */
__wasi_errno_t __wasix_fd_filestat_get_ext(__wasi_fd_t fd, uint32_t *owner2);
__wasi_errno_t __wasix_path_filestat_get_ext(__wasi_fd_t fd, uint32_t flags, const char *path, size_t path_len, uint32_t *owner2);
/* firebox#Q2Y — host-authoritative POSIX access/faccessat. `amode` is the
 * R_OK|W_OK|X_OK mask; `flags` accepts AT_EACCESS|AT_SYMLINK_NOFOLLOW. The
 * host snapshots real/effective ids plus supplementary groups atomically and
 * checks lossless mode/owner metadata including directory-prefix search.
 * ABI: this additive import changes the provider projection, so the provider
 * must be emitted under a NEW generation; preserving the prior generation is
 * invalid even though existing imports remain source-compatible. */
__wasi_errno_t __wasix_path_access(__wasi_fd_t fd, const char *path, size_t path_len, uint32_t amode, uint32_t flags);
/* firebox#1K9 — POSIX fchdir(2): move the process cwd to an already-open
 * directory DESCRIPTOR. The runtime is the only party that can answer this
 * without consulting any ancestor's permission bits, because it holds both the
 * cwd and the descriptor table in which each directory inode carries its
 * guest-absolute path. Errors are the POSIX set: EBADF (no such descriptor),
 * ENOTDIR (the descriptor is not a directory). See fchdir.c for why the guest
 * does not reconstruct the path itself. */
__wasi_errno_t __wasix_fd_chdir(__wasi_fd_t fd);
__wasi_errno_t __wasix_path_mknod(__wasi_fd_t fd, const char *path, size_t path_len, uint32_t mode, uint64_t dev);

/* firebox#DNG — the file-mode creation mask lives in the RUNTIME, as Linux's
 * lives in the kernel: it survives exec and posix_spawn, and the runtime applies
 * it to every create (open O_CREAT, mkdir, mknod, AF_UNIX bind), including the
 * ones that carry no mode. `mask` with __WASIX_UMASK_QUERY set reads the mask
 * into *ret_old and changes nothing; otherwise the mask becomes mask & 0777 and
 * *ret_old receives the previous one. */
#define __WASIX_UMASK_QUERY (UINT32_C(0x80000000))
__wasi_errno_t __wasix_proc_umask(uint32_t mask, uint32_t *ret_old);

/* firebox#DBN — prctl(2) for the operations the runtime owns, with Linux's
 * operation numbers and argument checks: PR_SET/GET_PDEATHSIG (the signal a
 * process gets when the thread that created it exits), PR_SET/GET_DUMPABLE
 * (drives /proc ownership), PR_SET/GET_CHILD_SUBREAPER and
 * PR_SET/GET_NO_NEW_PRIVS. Any other op is EINVAL, as Linux answers an op it
 * does not know. a2..a5 are prctl's unsigned long arguments; a query that
 * stores an int takes its address in a2. *ret receives prctl's non-negative
 * return value. ABI: an additive import, so the provider that calls it is
 * emitted under a NEW generation. */
__wasi_errno_t __wasix_proc_prctl(uint32_t op, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5, int32_t *ret);

/* firebox#DNG/#J04 — create-with-mode in ONE step. __wasi_path_open2 plus the
 * open(2) mode: a file the call creates gets mode & 07777 & ~umask in the create
 * itself, so no observer sees it at another mode (create-then-fchmod let one).
 * An existing file's mode is untouched. Flag words are the same wire values
 * __wasi_path_open2 takes. */
__wasi_errno_t __wasix_path_open_mode(__wasi_fd_t fd, __wasi_lookupflags_t dirflags, const char *path, size_t path_len, uint16_t oflags, uint64_t fs_rights_base, uint64_t fs_rights_inheriting, uint16_t fdflags, uint16_t fdflagsext, uint32_t mode, __wasi_fd_t *retptr0);
/* firebox#DNG/#J04 — mkdir(2) with its mode in one step: mode & 01777 & ~umask. */
__wasi_errno_t __wasix_path_create_directory_mode(__wasi_fd_t fd, const char *path, size_t path_len, uint32_t mode);

/* firebox#DNG/#J04 — a posix_spawn `addopen` action whose create mode is valid:
 * the mode is a uint32_t in __wasi_proc_spawn_fd_op_t's tail padding, right after
 * `fdflagsext` (offset 52 on wasm32, 60 on wasm64; the struct size is unchanged).
 * A separate command, because a runtime reading an older guest's plain OPEN must
 * not trust padding bytes. */
#define __WASIX_PROC_SPAWN_FD_OP_NAME_OPEN_MODE (UINT8_C(5))
/* A posix_spawn `addclosefrom_np` action: closes every descriptor from `fd` up. */
#define __WASIX_PROC_SPAWN_FD_OP_NAME_CLOSE_FROM (UINT8_C(6))

/* fd_ioctl ASYMMETRY: on wasm32 __wasi_fd_ioctl is part of the committed generation
 * (api_wasix.h); only the wasm64 regen drops it, so it is declared here for wasm64
 * only (declaring it for wasm32 too would duplicate the generated prototype). */
#ifdef __wasm64__
__wasi_errno_t __wasi_fd_ioctl(__wasi_fd_t fd, uint32_t request, void *argp, int32_t *retptr0);
#endif

/* firebox#8B5 HYBRID — cooperative signal-poll. The wasmer `SignalPoll`
 * middleware injects throttled calls to the `__fbx_signal_poll` host import so a
 * thread spinning in JIT'd wasm reaches the host signal-drain. See
 * __wasixlibc_firebox.c for the full rationale. */
int32_t __fbx_signal_poll(void);

/* firebox#MHZ/#BDY (heavy half firebox#K9N) — the per-process POSIX credential
 * imports (jmfirth/wasmer#firebox-patches). Host-authoritative: the credential
 * lives in WasiProcess; the guest getXid/setXid wrappers call these on EVERY
 * invocation (never cached — a setuid must be immediately visible to a later
 * getuid).
 *
 * READ path (#MHZ):
 *   __wasix_proc_getcred(cred6) — writes SIX packed uint32_t at cred6 in the
 *     pinned order {ruid, euid, suid, rgid, egid, sgid} (24 bytes).
 *   __wasix_proc_getgroups(buf, buf_len, ret_count) — POSIX getgroups probe
 *     semantics: *ret_count ALWAYS receives the true supplementary count;
 *     buf_len==0 → count-only Success (buf untouched);
 *     0 < buf_len < ngroups → EINVAL; else buf is filled with ngroups entries.
 *
 * WRITE path (#BDY):
 *   __wasix_proc_setcred(which, id_a, id_b, id_c) — `which` selects the Linux
 *     KERNEL syscall (0=setuid 1=setreuid 2=setresuid 3=setgid 4=setregid
 *     5=setresgid; there is deliberately NO seteuid/setegid code — those are
 *     library functions over setresuid/setresgid, exactly as musl builds them).
 *     (uint32_t)-1 = "unchanged" for the re-/res- forms, invalid-id → EINVAL
 *     for the single-arg forms. POSIX privilege rules are enforced HOST-side
 *     (euid==0 is privileged) → EPERM/EINVAL as Linux would.
 *   __wasix_proc_setgroups(buf, buf_len) — privileged-only (EPERM otherwise);
 *     buf_len==0 clears the supplementary set. setgroups(n, list) →
 *     __wasix_proc_setgroups(list, n) (note the swapped arg order).
 */
__wasi_errno_t __wasix_proc_getcred(uint32_t *cred6);
__wasi_errno_t __wasix_proc_getgroups(uint32_t *buf, size_t buf_len, size_t *ret_count);
__wasi_errno_t __wasix_proc_setcred(uint32_t which, uint32_t id_a, uint32_t id_b, uint32_t id_c);
__wasi_errno_t __wasix_proc_setgroups(const uint32_t *buf, size_t buf_len);

/* firebox#R63 — sched_set*(2) write-permission probe. Given a target pid, returns
 * __WASI_ERRNO_SUCCESS (0) when the CALLER's credentials permit setting that
 * target's scheduling parameters per Linux check_same_owner (EUID-ONLY: caller
 * euid == target euid or ruid, or caller euid 0), __WASI_ERRNO_PERM for a foreign
 * owner, __WASI_ERRNO_SRCH for a missing/reaped pid. pid == 0 (the calling
 * process) is self → Success. This is the euid-vs-ruid sibling of kill's
 * ruid-INCLUSIVE rule: the guest sched_set* wrappers MUST route through this, NOT
 * kill(pid, 0), whose permission model gives the opposite answer under a partial
 * (seteuid) privilege drop (firebox#R63). The read/existence probe stays on kill.
 * Host: lib/wasix/src/syscalls/wasix/sched_check_owner.rs. */
__wasi_errno_t __wasix_sched_check_owner(uint32_t pid);

/* firebox#1GJ — host side of setrlimit(RLIMIT_NOFILE, …). Apply the process's
 * (soft, hard) fd-count limit to the host fd table, which is what actually
 * enforces it: an fd number allocated at or above `soft` fails with EMFILE.
 * Returns __WASI_ERRNO_SUCCESS (0) on success, or Linux's unprivileged
 * setrlimit(2) errnos surfaced verbatim: __WASI_ERRNO_INVAL when soft > hard,
 * __WASI_ERRNO_PERM for a hard-limit RAISE (the sandbox grants no
 * CAP_SYS_RESOURCE). The guest setrlimit(RLIMIT_NOFILE) wrapper routes through
 * this so the enforced limit moves; getrlimit reads it back through
 * __wasix_resource_get_nofile (firebox#48H).
 * Both args are 64-bit (rlim_t) regardless of pointer width, so the host takes
 * i64/i64 → registered identically in wasix_32v1 and wasix_64v1.
 * Host: lib/wasix/src/syscalls/wasix/resource_set_nofile.rs. */
__wasi_errno_t __wasix_resource_set_nofile(uint64_t soft, uint64_t hard);

/* firebox#48H — host side of getrlimit(RLIMIT_NOFILE, …), the read companion to
 * __wasix_resource_set_nofile. Writes the host fd table's limit — the one it
 * actually enforces — as out[0] = soft, out[1] = hard. An unset process reads
 * the fd table's finite default, never RLIM_INFINITY: Linux never reports an
 * infinite RLIMIT_NOFILE, and programs size tables from it. `out` is a guest
 * pointer, so the host import is width-generic (wasix_32v1 / wasix_64v1).
 * Host: lib/wasix/src/syscalls/wasix/resource_get_nofile.rs. */
__wasi_errno_t __wasix_resource_get_nofile(uint64_t *out);

/* firebox#1QR — the blocked signal mask a freshly instantiated guest must START
 * WITH: POSIX signal-mask inheritance across posix_spawn(3), plus the
 * POSIX_SPAWN_SETSIGMASK override. The WASIX posix_spawn path honoured neither —
 * it returned 0 and the child ran with an all-zero mask, because the child is a
 * NEW instance with NEW linear memory and nothing carried the mask over. The
 * mask cannot ride proc_spawn2 (seven params, none a mask; widening it is an
 * instantiation-time link error for every prebuilt .webc) and cannot ride the
 * disposition array (a two-variant enum with no `blocked` state — riding it
 * would conflate *blocked*, which pends, with *ignored*, which discards). So the
 * host reads the PARENT's live blocked_sigmask at proc_spawn2, records it on the
 * child, and the child pulls it back HERE, once, from __wasi_init_signals,
 * before it replays the inherited dispositions.
 *
 * `mask` is a single uint64_t: bit n is signal n+1, the same indexing
 * struct pthread.blocked_sigmask uses (64 bits is all of _NSIG, and it is the
 * same 8 little-endian bytes on wasm32 — two unsigned long — and wasm64 — one).
 *
 * Returns __WASI_ERRNO_SUCCESS (0) and writes *mask when a mask was recorded, or
 * __WASI_ERRNO_NOENT WITHOUT writing *mask when none was — a root process, or a
 * child spawned by a host predating this call.
 *
 * ⛔ PRESENCE IS CARRIED BY THE ERRNO, NEVER BY THE VALUE. Success with *mask == 0
 * is a REAL answer: a parent that called posix_spawnattr_setsigmask() with an
 * empty set asked for a GUARANTEED clean mask. Treating absent as empty
 * recreates firebox#1QR for exactly those callers; treating empty as absent
 * leaves the child holding the parent's mask instead. The caller must be
 * fail-soft (leave its own mask alone on any non-Success), never fatal — the
 * firebox#9AV posture for the disposition replay this sits in front of.
 * Host: lib/wasix/src/syscalls/wasix/proc_get_sigmask.rs. */
__wasi_errno_t __wasix_proc_get_sigmask(uint64_t *mask);

/* firebox#BZ5 — stage the process-group id that POSIX_SPAWN_SETPGROUP asks the
 * NEXT `proc_spawn2` from THIS THREAD to stamp on its child, before that child
 * can run.
 *
 * The WASIX `posix_spawn` path dropped SETPGROUP and returned 0: the child
 * landed in the parent's group while the caller was told it was in the
 * requested one. `pgid` is what the host's group signal scan delivers on, so a
 * job-control `kill(-pgid, SIGINT)` hit the wrong set of processes.
 *
 * The request cannot be applied by the parent AFTER the spawn — `proc_spawn2`
 * returns while the child is already dispatched, which re-opens the very race
 * SETPGROUP exists to close — and it cannot ride firebox#1QR's live-state
 * channel, because `pgid == 0` ("make the CHILD a group leader") has no
 * representation in the parent's own pgid. So it is staged here and consumed by
 * the next `proc_spawn2`, which resolves it (`0` -> the child's own pid) and
 * stamps it on the child's process record BEFORE dispatch.
 *
 * ⛔ STAGING IS PER-THREAD AND CONSUMED EXACTLY ONCE. `proc_spawn2` TAKES the
 * slot at its top, on every path including its early error returns, so a staged
 * value can never leak into a later, unrelated spawn. A single `posix_spawn`
 * runs on one guest thread, so per-thread staging is race-free by construction
 * against a concurrent spawn from a sibling thread — per-PROCESS staging would
 * not be.
 *
 * `pgid` is a `pid_t` on the wire as `uint32_t`; the host recovers the sign.
 * Returns __WASI_ERRNO_SUCCESS when the request was recorded, or
 * __WASI_ERRNO_INVAL for a negative `pgid` (POSIX's EINVAL for `setpgid`).
 * ⛔ The caller must NOT be fail-soft: a request that cannot be recorded has to
 * surface as `posix_spawn`'s return value (EINVAL, or ENOSYS for a runtime that
 * does not export this at all), never as the 0 that made this a fail-open.
 * Host: lib/wasix/src/syscalls/wasix/proc_stage_spawn_pgid.rs. */
__wasi_errno_t __wasix_proc_stage_spawn_pgid(uint32_t pgid);

/* firebox#7RS — POSIX sessions, backed by the host's per-process `sid` (beside
 * `pgid`, inherited across fork/spawn, kept across exec).
 *
 * __wasix_proc_setsid: make the caller the leader of a new session and of a
 * new process group, both named after its pid, and write that id to *ret_sid.
 * __WASI_ERRNO_PERM when a process group with the caller's pid as its id
 * already exists (in particular when the caller is a group leader).
 *
 * __wasix_proc_get_sid: write the session id of `pid` (0 = the caller) to
 * *ret_sid. __WASI_ERRNO_SRCH for a negative or unknown pid.
 *
 * __wasix_proc_stage_spawn_setsid: POSIX_SPAWN_SETSID for the NEXT proc_spawn2
 * from this thread, staged and consumed exactly like
 * __wasix_proc_stage_spawn_pgid above. The host applies it before SETPGROUP,
 * in musl's child order. Always __WASI_ERRNO_SUCCESS on a runtime that has it.
 *
 * Host: lib/wasix/src/syscalls/wasix/proc_setsid.rs, proc_get_sid.rs,
 * proc_stage_spawn_pgid.rs. */
__wasi_errno_t __wasix_proc_setsid(uint32_t *ret_sid);
__wasi_errno_t __wasix_proc_get_sid(uint32_t pid, uint32_t *ret_sid);
__wasi_errno_t __wasix_proc_stage_spawn_setsid(void);

/* firebox#25D / #9FB — network-interface enumeration, the one source for
 * getifaddrs, if_nameindex, if_nametoindex and if_indextoname.
 *
 * Fixed 104-byte records with no pointers, so the layout is identical under
 * wasix_32v1 and wasix_64v1. `flags` are Linux IFF_* values and `hatype` a
 * Linux ARPHRD_* value. `name` is the host's interface name as bytes (not
 * necessarily UTF-8), NUL-padded.
 *   LINK record:  addr[0..addr_len) is the hardware address (up to Linux
 *                 MAX_ADDR_LEN, 32), aux[0..aux_len) the link broadcast/peer
 *                 address, hatype the hardware type.
 *   INET record:  addr[0..addr_len) is the address in network order with its
 *                 prefix length and scope_id; aux[0..aux_len) the broadcast
 *                 (IFF_BROADCAST) or peer (IFF_POINTOPOINT) address with its
 *                 own aux_scope_id. aux_len 0 means absent.
 * Records come in getifaddrs order: per interface, the LINK record first, then
 * its INET records.
 *
 * *count: in = capacity of `buf` in records, out = records required. Returns
 * __WASI_ERRNO_OVERFLOW (with *count written, buf untouched) when the capacity
 * is short, __WASI_ERRNO_NOTSUP when the network backend has no interface model
 * (no --net; the browser). A bad pointer writes nothing.
 * Host: lib/wasix/src/syscalls/wasix/port_if_list.rs. */
#define __WASIX_IF_KIND_LINK  0
#define __WASIX_IF_KIND_INET4 1
#define __WASIX_IF_KIND_INET6 2
struct __wasix_if_rec {
    uint32_t index;        /*   0 */
    uint32_t flags;        /*   4 */
    uint8_t  name[16];     /*   8 */
    uint8_t  kind;         /*  24 */
    uint8_t  prefix_len;   /*  25 */
    uint8_t  addr_len;     /*  26 */
    uint8_t  aux_len;      /*  27 */
    uint16_t hatype;       /*  28 */
    uint16_t _pad;         /*  30 */
    uint32_t scope_id;     /*  32 */
    uint32_t aux_scope_id; /*  36 */
    uint8_t  addr[32];     /*  40 */
    uint8_t  aux[32];      /*  72 */
};                         /* 104 */
#ifndef __cplusplus
_Static_assert(sizeof(struct __wasix_if_rec) == 104, "__wasix_if_rec is a 104-byte ABI record");
#endif
__wasi_errno_t __wasix_port_if_list(struct __wasix_if_rec *buf, uint64_t *count);

/* firebox#25D: the whole list in one malloc'd array (free() it), retrying while
 * the host reports EOVERFLOW. Returns 0 or a __wasi_errno_t; ENOMEM on
 * allocation failure. Internal to libc (getifaddrs, if_*). */
__wasi_errno_t __wasix_if_list_fetch(struct __wasix_if_rec **out, size_t *count);

/* firebox#25D — the host's sysinfo(2) facts. out = uint64_t[12]:
 *   { uptime_s, load1, load5, load15 (<< SI_LOAD_SHIFT),
 *     totalram, freeram, sharedram, bufferram, totalswap, freeswap (bytes),
 *     procs, 0 }
 * A pointer-free record, so one layout under wasix_32v1 (i32)->i32 and
 * wasix_64v1 (i64)->i32. __WASI_ERRNO_NOSYS when the runtime has no host
 * source (the browser); __WASI_ERRNO_FAULT for a bad `out`.
 * Host: lib/wasix/src/syscalls/wasix/system_info.rs. */
#define __WASIX_SYSTEM_INFO_WORDS 12
__wasi_errno_t __wasix_system_info(uint64_t *out);

/* firebox#7VA — the one statfs(2) import, behind statfs, fstatfs, statvfs and
 * fstatvfs in both families: the facts for the filesystem holding the file
 * `path` names relative to the directory `fd` (symlinks followed), or, for an
 * EMPTY path (path_len 0), the file `fd` itself, as AT_EMPTY_PATH does. `out`
 * is uint64_t[11] = {f_type, f_bsize, f_blocks, f_bfree, f_bavail, f_files,
 * f_ffree, f_fsid (both halves, low first), f_namelen, f_frsize, f_flags},
 * Linux values throughout. ENOSYS when the runtime has no source.
 * Host: lib/wasix/src/syscalls/wasix/fs_stats.rs. */
__wasi_errno_t __wasix_path_statfs(__wasi_fd_t fd, const char *path, size_t path_len, uint64_t *out);

/* firebox#25D — the host kernel's CLOCK_REALTIME discipline as a read-only
 * adjtimex(modes = 0) reports it. out = int64_t[20]:
 *   { state (TIME_OK..TIME_ERROR), status (STA_*, STA_NANO verbatim),
 *     offset, freq, maxerror, esterror, constant, precision, tolerance, tai,
 *     ppsfreq, jitter, shift, stabil, jitcnt, calcnt, errcnt, stbcnt,
 *     adjtime_offset (pending adjtime() slew, us), valid }
 * `valid` bit __WASIX_CLOCK_DISCIPLINE_ADJTIME_VALID says adjtime_offset
 * carries a host value (a macOS host has no unprivileged source for it).
 * Read-only: there is no write half. Same widths and errnos as system_info.
 * Host: lib/wasix/src/syscalls/wasix/system_info.rs. */
#define __WASIX_CLOCK_DISCIPLINE_WORDS 20
#define __WASIX_CLOCK_DISCIPLINE_ADJTIME_VALID 1
__wasi_errno_t __wasix_clock_discipline_get(int64_t *out);

/* firebox#EQS — additive timerfd imports. Times are four signed 64-bit
 * words: interval (seconds, nanoseconds), then value (seconds, nanoseconds).
 * A fixed layout keeps the wasm32 timespec padding out of the host ABI. */
__wasi_errno_t __wasix_timerfd_create(int32_t clock, int32_t flags, int32_t *fd);
__wasi_errno_t __wasix_timerfd_settime(int32_t fd, int32_t flags,
                                    const int64_t *new_value, int64_t *old_value);
__wasi_errno_t __wasix_timerfd_gettime(int32_t fd, int64_t *value);
/* CLOCK_BOOTTIME is outside the preview1 clock ID set. query_resolution is
 * 0 for clock_gettime and 1 for clock_getres. The result is nanoseconds. */
__wasi_errno_t __wasix_clock_boottime_get(int32_t query_resolution, uint64_t *out);

#ifdef __cplusplus
}
#endif

#endif /* __wasi_api_firebox_h */
