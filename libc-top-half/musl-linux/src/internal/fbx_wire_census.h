/*
 * firebox#B16 L4b: the linux family's translation census.
 *
 * WHAT THIS IS. The linux provider is built from the same source tree as the
 * legacy one, against the frozen musl 1.2.6 headers (F). Its imports are
 * unchanged: every `__wasi_*` parameter, result and memory field still carries
 * a WASIX wire value. So wherever a libc ABI value (an AF_*, a SOCK_*, an
 * RTLD_*, an errno) meets a wire value, something must translate. In the legacy
 * build many libc constants ARE the wire numbers (AF_INET is
 * __WASI_ADDRESS_FAMILY_INET4), so code that passes a value straight through
 * works there by identity and silently goes wrong under Linux numbering:
 * AF_INET 2 is the wire's INET6. This file lists every place that can happen.
 *
 * HOW THE TYPE LIST IS MADE. Not by hand. The provider build generates
 * fbx_wire_types.h from api_wasix.h (Makefile-linux, rule `wire-types`): every
 * `typedef <t> __wasi_<x>_t;` that the header has `#define __WASI_<X>_*`
 * constants for. That is the method of probes/r4/wire-enum-types.txt (41
 * types at the pinned header), so the "Hidden type" typedefs that api_wasix.h
 * carries inside comments for the types api_wasi.h owns (fstflags,
 * lookupflags, oflags) are counted exactly as the probe counts them. fbx_wire.c
 * requires an FBX_CENSUS_<x> entry for every generated type, so a typedef
 * added to the header is a compile error in the provider until it has rows.
 *
 * ROW SHAPE. FBX_CENSUS_<x>(R) expands to rows
 *     R(<x>, DIR, MECH, "sites", "what crosses and why it is right")
 * DIR is TO (libc -> wire: an import parameter or a memory field libc writes)
 * or FROM (wire -> libc: a result or a field libc reads), or NONE.
 * MECH says how the linux build gets it right:
 *   XLATE     a translator in fbx_wire.c, driven by an FBX_MAP_<x> table below.
 *             Shared code calls it through <common/fbx_wire.h>, which is the
 *             identity in the legacy build (legacy bytes do not move).
 *   NAMED     shared code already maps NAME to NAME (`if (flags & MSG_PEEK)
 *             ri |= __WASI_RIFLAGS_RECV_PEEK`), so it is right under either
 *             header set. Nothing to add; the site is recorded so a later edit
 *             that turns it into a pass-through is visible as a census change.
 *   EXIST     an existing shared translator function (__wasilibc_*_to_wasi /
 *             _from_wasi), itself NAMED inside.
 *   IDENT     the wire numbering IS the Linux numbering for every value that
 *             crosses (the HOST's decode, read at the pinned host rev, not just
 *             the generated header). fbx_wire.c pins the Linux side of every
 *             value with a static assertion.
 *   INTERNAL  libc builds the value from wire constants for its own purposes;
 *             no program value reaches it.
 *   NOSITE    the import surface has this direction but no libc code uses it.
 * A NONE row names a type with no libc-visible counterpart, with the reason.
 * Every type has either a NONE row or rows in both directions (a NOSITE row is
 * a direction that exists only on paper); fbx_wire.c asserts that too.
 *
 * Host decodes were read at wasmer 79265411 (the Cargo.lock pin). Where the
 * generated header and the host disagree, the HOST is the wire, and the row
 * says so (epoll_ctl).
 */
#ifndef FBX_WIRE_CENSUS_H
#define FBX_WIRE_CENSUS_H

/* ==== the 41 wire types (alphabetical, as generated) ===================== */

#define FBX_CENSUS_address_family_ip(R) \
	R(address_family_ip, NONE, NONE, "no import, result or field is typed address_family_ip", \
	  "the generated header defines the IP-only subset (UNSPEC/INET4/INET6) and nothing uses the typedef; " \
	  "the same numbers travel as address_family tags, whose rows cover them")

#define FBX_CENSUS_address_family(R) \
	R(address_family, TO, XLATE, "socket(), socketpair() -> sock_open/sock_pair af", \
	  "legacy passed `domain` straight: Linux AF_INET 2 is wire INET6, AF_UNIX 1 is wire INET4. " \
	  "AF_UNIX/AF_INET/AF_INET6 map; any other family is EAFNOSUPPORT before the import, as Linux " \
	  "answers a family it has no protocol for") \
	R(address_family, TO, NAMED, "sockaddr_to_wasi (common/net.h): bind, connect, sendto, sendmsg", \
	  "tag set by name from sa_family") \
	R(address_family, FROM, NAMED, "wasi_to_sockaddr (common/net.h): accept, getsockname, getpeername, recvfrom, recvmsg", \
	  "sa_family set by name from the tag; result rows accept/getsockname/getpeername/recvfrom sa_family") \
	R(address_family, FROM, NAMED, "getifaddrs (sys/socket/getifaddrs.c)", \
	  "family chosen by name from the record kind (INET4 -> AF_INET, else AF_INET6, LINK -> AF_PACKET)") \
	R(address_family, FROM, XLATE, "getsockopt(SO_DOMAIN) and sockopt_classify (sys/socket/sockopt_impl.h)", \
	  "sock_get_opt_size(DOMAIN) answers a wire family in a filesize; so does sock_addr_local's tag on the " \
	  "fallback. Legacy returned it raw (SO_DOMAIN == 1 for AF_INET), and every `family == AF_INET` test " \
	  "after it compared numbers from two spaces") \
	R(address_family, FROM, XLATE, "getaddrinfo: lookup_name.c name_from_wasi, .family = addrs[i].tag", \
	  "the resolver's __wasi_addr_t tag became ai_family raw; Linux AF_INET is 2")

#define FBX_CENSUS_advice(R) \
	R(advice, TO, XLATE, "posix_fadvise() -> fd_advise", \
	  "SEQUENTIAL and RANDOM are swapped between Linux (2, 1) and the wire (1, 2); the legacy static " \
	  "assertions hold only for legacy numbering. Unknown advice is EINVAL (Linux fadvise64)") \
	R(advice, FROM, NOSITE, "-", "no import returns an advice")

#define FBX_CENSUS_bool(R) \
	R(bool, NONE, NONE, "fd_dup2 cloexec, proc_fork, setitimer repeat, futex results, sock opt flags, tty_t", \
	  "C truthiness. libc writes __WASI_BOOL_TRUE/FALSE from its own conditions and reads results as " \
	  "== __WASI_BOOL_TRUE; no program constant is a __wasi_bool_t")

#define FBX_CENSUS_clockid(R) \
	R(clockid, TO, EXIST, "__wasilibc_clockid_from_any_checked (common/clock.h): clock_gettime/getres/settime/nanosleep, timer_create, pthread_condattr_setclock", \
	  "the checked translator accepts Linux ints 0..3, which equal the wire's REALTIME/MONOTONIC/" \
	  "PROCESS_CPUTIME_ID/THREAD_CPUTIME_ID (IDENT), and the pointer ABI the legacy headers use. " \
	  "CLOCK_BOOTTIME (7) never reaches clock_time_get: it is the separate clock_boottime_get import " \
	  "(#EP2: guest MONOTONIC excludes host sleep, BOOTTIME includes it). Named CPU clocks keep Linux's " \
	  "encoding on cpu_clock_get") \
	R(clockid, TO, XLATE, "the same translator, linux family only: CLOCK_MONOTONIC_RAW, _COARSE, CLOCK_REALTIME_COARSE", \
	  "Linux defines them and the frozen headers declare them; the host has one monotonic and one " \
	  "realtime source, so COARSE is that clock (a coarser resolution is an implementation choice) and " \
	  "MONOTONIC_RAW is MONOTONIC (the guest has no NTP slewing to exclude). CLOCK_TAI and the _ALARM " \
	  "clocks stay EINVAL: Linux itself answers EINVAL for an ALARM clock without RTC support, and TAI " \
	  "needs a host offset nothing carries") \
	R(clockid, FROM, NOSITE, "-", "no import returns a clockid")

#define FBX_CENSUS_dircookie(R) \
	R(dircookie, NONE, NONE, "fd_readdir cookie, __wasi_dirent_t.d_next", \
	  "an opaque position. libc stores it in DIR and hands it out only through telldir/seekdir, whose " \
	  "value POSIX leaves unspecified; __WASI_DIRCOOKIE_START (0) is used only internally (rewinddir)")

#define FBX_CENSUS_disposition(R) \
	R(disposition, TO, INTERNAL, "posix_spawn.c signal_dispositions (proc_spawn2)", \
	  "libc writes DEFAULT/IGNORE from posix_spawnattr sigdefault and its own handler table") \
	R(disposition, FROM, INTERNAL, "sigaction.c startup: proc_signals_get", \
	  "inherited IGNORE becomes the SIG_IGN sentinel (1, a reserved table slot, F) by name")

#define FBX_CENSUS_dl_flags(R) \
	R(dl_flags, TO, XLATE, "dlopen() -> __wasi_dlopen flags (ldso/dlopen.c)", \
	  "dlopen.c passed `mode` straight. Linux RTLD_GLOBAL is 256 (wire GLOBAL is 4), RTLD_NOLOAD is 4 " \
	  "(= wire GLOBAL), RTLD_NODELETE is 4096 (wire 16). Unknown bits are dropped, as musl's dlopen " \
	  "ignores them. NOTE: the pinned host honours only GLOBAL (dlopen.rs: flags.contains(GLOBAL)); " \
	  "NOLOAD and NODELETE are carried to it and ignored") \
	R(dl_flags, FROM, NOSITE, "-", "no import returns dl flags")

#define FBX_CENSUS_epoll_ctl(R) \
	R(epoll_ctl, TO, IDENT, "epoll_ctl() -> __wasi_epoll_ctl op (linux/epoll.c)", \
	  "the generated header says ADD 0 / MOD 1 / DEL 2, but the host decodes Linux's numbers " \
	  "(wasix_manual.rs EpollCtl::from_native: 0|1 ADD, 2 DEL, 3 MOD). The host is the wire, so " \
	  "Linux EPOLL_CTL_ADD/DEL/MOD (1/2/3) pass unchanged; translating to the header's numbers " \
	  "would turn ADD into ADD-by-accident and MOD into ADD") \
	R(epoll_ctl, FROM, NOSITE, "-", "no import returns an epoll op")

#define FBX_CENSUS_epoll_type(R) \
	R(epoll_type, TO, NAMED, "epoll_ctl() ev2.events (linux/epoll.c)", \
	  "bit by bit by name, EPOLLEXCLUSIVE included; EPOLLPRI is 2 under Linux (the legacy header has 1)") \
	R(epoll_type, FROM, NAMED, "epoll_pwait() ev[c].events", "bit by bit by name")

#define FBX_CENSUS_errno(R) \
	R(errno, TO, NOSITE, "-", "no import takes an errno") \
	R(errno, FROM, XLATE, "__wasilibc_errno_from_wasi (errno/errno.c) and every caller", \
	  "the legacy map is NAMED (WASI name -> E name, __FBX_ERRNO_MAP) and the legacy E* are already " \
	  "Linux's numbers, but four rows land on names Linux lacks. The linux family's map is FBX_MAP_errno: " \
	  "NOTCAPABLE -> EPERM and MEMVIOLATION -> EFAULT (S0: ENOTCAPABLE/EMEMVIOLATION must never reach a " \
	  "linux program), UNKNOWN and any number past the map -> EIO, PENDING -> EAGAIN")

#define FBX_CENSUS_eventfdflags(R) \
	R(eventfdflags, TO, XLATE, "eventfd() -> fd_event flags (linux/eventfd.c)", \
	  "legacy passed (uint16_t)flags. The host reads only SEMAPHORE (fd_event.rs), and the cast drops " \
	  "EFD_CLOEXEC (0x80000) anyway, so EFD_NONBLOCK and EFD_CLOEXEC were false successes. The linux " \
	  "family sends SEMAPHORE alone, applies NONBLOCK and CLOEXEC with fcntl after creation (the shape " \
	  "socket() uses), and answers EINVAL for any other bit (Linux eventfd2)") \
	R(eventfdflags, FROM, NOSITE, "-", "no import returns eventfd flags")

#define FBX_CENSUS_eventrwflags(R) \
	R(eventrwflags, TO, NOSITE, "-", "libc never writes an event") \
	R(eventrwflags, FROM, NAMED, "poll() (poll/poll.c), pselect", \
	  "HANGUP/ERROR/READ_CLOSED become POLLHUP/POLLERR/POLLRDHUP by name; POLL* are Linux's numbers " \
	  "under the frozen headers (the legacy POLLPRI/POLLOUT/POLLERR/POLLHUP/POLLNVAL differ)")

#define FBX_CENSUS_eventtype(R) \
	R(eventtype, TO, INTERNAL, "poll(), pselect(), clock_nanosleep() subscriptions", \
	  "libc picks CLOCK/FD_READ/FD_WRITE from its own logic; Linux has no such constant") \
	R(eventtype, FROM, INTERNAL, "the same, reading event.type", "compared against the wire names")

#define FBX_CENSUS_fdflags(R) \
	R(fdflags, TO, EXIST, "__wasilibc_fdflags_to_wasi: openat, posix_spawn addopen; fcntl F_SETFL; ioctl FIONBIO", \
	  "O_APPEND/O_DSYNC/O_NONBLOCK/O_RSYNC/O_SYNC by name; the legacy O_* already have Linux's numbers " \
	  "(#87F), equal under both header sets") \
	R(fdflags, TO, NAMED, "accept4() (sys/socket/accept.c)", "SOCK_NONBLOCK -> __WASI_FDFLAGS_NONBLOCK") \
	R(fdflags, FROM, EXIST, "__wasilibc_fdflags_from_wasi: fcntl F_GETFL", "by name")

#define FBX_CENSUS_fdflagsext(R) \
	R(fdflagsext, TO, EXIST, "__wasilibc_fdflagsext_to_wasi: openat, posix_spawn; fcntl F_SETFD, dup3", \
	  "O_CLOEXEC / FD_CLOEXEC -> CLOEXEC by name") \
	R(fdflagsext, FROM, NAMED, "fcntl F_GETFD (fcntl/fcntl.c)", "CLOEXEC -> FD_CLOEXEC by name")

#define FBX_CENSUS_filetype(R) \
	R(filetype, TO, NOSITE, "-", "path_mknod takes a mode (S_IFIFO), not a filetype") \
	R(filetype, FROM, NAMED, "stat_impl.h to_public_stat (st_mode), readdir __wasilibc_filetype_to_dt (d_type), sockopt_classify (SO_TYPE)", \
	  "a switch over wire names into S_IF*/DT_*/SOCK_*; S_IF* and DT_* are identical in both header sets")

#define FBX_CENSUS_fstflags(R) \
	R(fstflags, TO, NAMED, "utimens_get_timestamps (common/time.h): utimensat, futimens", \
	  "tv_nsec == UTIME_NOW / UTIME_OMIT by name -> ATIM(_NOW)/MTIM(_NOW). The names move from -1/-2 to " \
	  "Linux's (1<<30)-1 / (1<<30)-2; the false-success row is utimensat(UTIME_NOW)") \
	R(fstflags, FROM, NOSITE, "-", "no import returns fstflags")

#define FBX_CENSUS_join_flags(R) \
	R(join_flags, TO, NAMED, "waitpid, wait4, waitid -> proc_join flags (process/__fbx_wait.c)", \
	  "WNOHANG -> NON_BLOCKING, WSTOPPED -> WAKE_STOPPED, WCONTINUED -> WAKE_CONTINUED, WNOWAIT -> NO_REAP, " \
	  "no WEXITED -> IGNORE_EXITED, a group selector -> PROCESS_GROUP, by name (#20G)") \
	R(join_flags, FROM, NOSITE, "-", "no import returns join flags")

#define FBX_CENSUS_join_status_type(R) \
	R(join_status_type, NONE, NONE, "proc_join result tag", \
	  "libc decodes NOTHING/EXIT_NORMAL/EXIT_SIGNAL/STOPPED/CONTINUED by name into si_code and the Linux " \
	  "wait-status word; the tag itself never reaches a program")

#define FBX_CENSUS_lookupflags(R) \
	R(lookupflags, TO, NAMED, "linkat (AT_SYMLINK_FOLLOW -> SYMLINK_FOLLOW); fstatat, utimensat, faccessat (AT_SYMLINK_NOFOLLOW clear -> SYMLINK_FOLLOW); openat (O_NOFOLLOW clear); posix_spawn", \
	  "by name. Linux AT_SYMLINK_FOLLOW is 1024 (legacy 2); linkat tests `flag & AT_SYMLINK_FOLLOW`, so it " \
	  "follows under either header set. False-success row: linkat(AT_SYMLINK_FOLLOW) follows") \
	R(lookupflags, FROM, NOSITE, "-", "no import returns lookupflags")

#define FBX_CENSUS_oflags(R) \
	R(oflags, TO, EXIST, "__wasilibc_oflags_to_wasi: openat, posix_spawn", \
	  "O_CREAT/O_DIRECTORY/O_EXCL/O_TRUNC by name; numbers equal in both header sets") \
	R(oflags, FROM, NOSITE, "-", "no import returns oflags")

#define FBX_CENSUS_option(R) \
	R(option, NONE, NONE, "proc_join pid, sock_get_opt_time, linger/timeval options", \
	  "the NONE/SOME tag of a wire option type; libc builds and reads it by name")

#define FBX_CENSUS_preopentype(R) \
	R(preopentype, NONE, NONE, "fd_prestat_get (preopens.c)", \
	  "WASI's preopen protocol; libc consumes it at startup to resolve paths. Linux has no preopens")

#define FBX_CENSUS_proc_spawn_fd_op_name(R) \
	R(proc_spawn_fd_op_name, TO, INTERNAL, "posix_spawn file actions -> __wasi_proc_spawn_fd_op_t.cmd (process/posix_spawn.c)", \
	  "libc maps its own file-action records to CLOSE/DUP2/OPEN/CHDIR/FCHDIR; posix_spawn_file_actions_t " \
	  "is opaque, so no program constant is involved. The record's oflags/fdflags/fdflagsext/dirflags " \
	  "fields are covered by those types' EXIST/NAMED rows") \
	R(proc_spawn_fd_op_name, FROM, NOSITE, "-", "no import returns one")

#define FBX_CENSUS_riflags(R) \
	R(riflags, TO, NAMED, "recv, recvfrom, recvmsg -> sock_recv(_from) ri_flags", \
	  "MSG_PEEK/MSG_WAITALL/MSG_TRUNC/MSG_DONTWAIT by name; MSG_* equal in both header sets") \
	R(riflags, FROM, NOSITE, "-", "results are roflags")

#define FBX_CENSUS_rights(R) \
	R(rights, NONE, NONE, "path_open(2), fd_fdstat_*, proc_spawn_fd_op_t", \
	  "WASI capability bits. libc derives them from the access mode by name (openat_impl); Linux has no " \
	  "rights, and no program value is a right. O_PATH (musl's O_SEARCH/O_EXEC) is the access-less open: no " \
	  "FD_READ, FD_WRITE or FD_READDIR, which the host answers with a path descriptor (L7)")

#define FBX_CENSUS_roflags(R) \
	R(roflags, TO, NOSITE, "-", "libc never sends roflags") \
	R(roflags, FROM, NAMED, "recvmsg msg_flags (sys/socket/recvmsg.c)", "RECV_DATA_TRUNCATED -> MSG_TRUNC by name")

#define FBX_CENSUS_sdflags(R) \
	R(sdflags, TO, XLATE, "shutdown() -> sock_shutdown how (sys/socket/shutdown.c)", \
	  "legacy passed `how` straight, asserted SHUT_RD == SDFLAGS_RD. Linux SHUT_RD/WR/RDWR are 0/1/2; " \
	  "the wire is a bit set RD 1 | WR 2. Any other value is EINVAL (checked by name before)") \
	R(sdflags, FROM, NOSITE, "-", "no import returns sdflags")

#define FBX_CENSUS_siflags(R) \
	R(siflags, TO, NAMED, "send, sendto, sendmsg -> sock_send(_to) si_flags", \
	  "MSG_DONTWAIT -> SEND_DONT_WAIT, MSG_NOSIGNAL -> bit 1 (firebox#MX0) by name") \
	R(siflags, FROM, NOSITE, "-", "no import returns siflags")

#define FBX_CENSUS_signal(R) \
	R(signal, TO, IDENT, "kill, raise, sigqueue, pthread_kill, abort, aio, mq, timer_create -> proc_signal, thread_signal, proc_raise(_interval)", \
	  "the wire's discriminants are Linux's numbers 1..31 (STKFLT 16, CHLD 17), and the host carries the " \
	  "RT range 32..64 with discriminants equal to Linux (bindings.rs Signal). _NSIG is 65 in both families") \
	R(signal, FROM, IDENT, "proc_join STOPPED/EXIT_SIGNAL payload, errno_signal_t, proc_signals_get .sig", "same numbering")

#define FBX_CENSUS_sock_option(R) \
	R(sock_option, TO, NAMED, "setsockopt/getsockopt via sockopt_table (sys/socket/sockopt_impl.h), fcntl, pthread_cancel", \
	  "every (level, optname) row is by name: SOL_SOCKET is 1 under Linux (legacy 0x7fffffff) and the SO_* " \
	  "move (S0: 20 class-ii SO_* rows), all absorbed by the table. The eight WASIX-only SOL_SOCKET spellings " \
	  "(SO_NODELAY, SO_ONLYV6, SO_MCASTLOOPV4/V6, SO_TTL, SO_MCASTTTLV4, SO_CONNTIMEO, SO_ACCPTIMEO) do not " \
	  "exist in Linux and are legacy-only rows") \
	R(sock_option, FROM, NOSITE, "-", "no import returns an option name")

#define FBX_CENSUS_sock_proto(R) \
	R(sock_proto, TO, IDENT, "socket(), socketpair() -> sock_open/sock_pair protocol", \
	  "the wire enum IS the IP protocol number space 0..262 (SockProto::from_native), as IPPROTO_* is") \
	R(sock_proto, FROM, IDENT, "getsockopt(SO_PROTOCOL)", "same numbering")

#define FBX_CENSUS_sock_status(R) \
	R(sock_status, NONE, NONE, "sock_status (no libc caller)", "a WASIX socket lifecycle state; Linux has no counterpart")

#define FBX_CENSUS_sock_type(R) \
	R(sock_type, TO, XLATE, "socket(), socketpair() -> sock_open/sock_pair socktype", \
	  "after SOCK_CLOEXEC/SOCK_NONBLOCK are masked by name. Linux SOCK_SEQPACKET is 5 (wire 4) and Linux " \
	  "SOCK_RDM 4 is the wire's SEQPACKET. STREAM/DGRAM/RAW/SEQPACKET map; RDM, DCCP and PACKET are " \
	  "ESOCKTNOSUPPORT; anything else is EINVAL (Linux sock_create)") \
	R(sock_type, FROM, NAMED, "sockopt_classify via fs_filetype (SOCKET_DGRAM/STREAM/SEQPACKET/RAW)", "by name") \
	R(sock_type, FROM, XLATE, "sockopt_classify via sock_get_opt_size(TYPE) -> getsockopt(SO_TYPE)", \
	  "the answer was used raw: SO_TYPE was 4 on a SEQPACKET socket where Linux says 5")

#define FBX_CENSUS_stdio_mode(R) \
	R(stdio_mode, NONE, NONE, "proc_spawn (no libc caller)", \
	  "the legacy spawn's per-stream PIPED/INHERIT/NULL/LOG; posix_spawn uses proc_spawn2 with fd ops")

#define FBX_CENSUS_stream_security(R) \
	R(stream_security, NONE, NONE, "port_bridge", "a WASIX network-bridge encryption level; no Linux API")

#define FBX_CENSUS_subclockflags(R) \
	R(subclockflags, TO, IDENT, "clock_nanosleep() (time/clock_nanosleep.c)", \
	  "TIMER_ABSTIME is 1 in both header sets and the wire's ABSTIME is 1; the existing static assertion " \
	  "holds under Linux") \
	R(subclockflags, FROM, NOSITE, "-", "no import returns subclock flags")

#define FBX_CENSUS_thread_flags(R) \
	R(thread_flags, NONE, NONE, "__wasi_thread_state_t.flags (no libc user)", "WASIX thread bookkeeping; no Linux API")

#define FBX_CENSUS_wasm_value_type(R) \
	R(wasm_value_type, NONE, NONE, "closure_prepare, reflect_signature (wasix/*.c, sigaction.c)", \
	  "wasm value types for host reflection; libc picks I32/I64 from sizeof(void *)")

#define FBX_CENSUS_whence(R) \
	R(whence, TO, IDENT, "lseek() -> fd_seek (unistd/lseek.c), sendfile restore", \
	  "SEEK_SET/CUR/END are 0/1/2 on the wire (Whence::from_native) and in Linux; the legacy assertions hold") \
	R(whence, TO, XLATE, "lseek() SEEK_DATA (3) / SEEK_HOLE (4), linux family only", \
	  "the wire has no DATA/HOLE. Linux's generic_file_llseek treats the whole file as data: SEEK_DATA at " \
	  "off < size is off, SEEK_HOLE at off < size is size (the implicit hole at EOF), and off >= size or " \
	  "off < 0 is ENXIO. The provider answers exactly that from fd_filestat_get and then seeks SET, " \
	  "which is what every filesystem without hole tracking does on Linux") \
	R(whence, FROM, NOSITE, "-", "no import returns a whence")

/* ==== raw numbers that are not wire enums (S0: "about 9 call sites") ===== */
#define FBX_CENSUS_RAW(R) \
	R(at_fdcwd, TO, XLATE, "mknodat() -> __wasix_path_mknod fd (stat/mknodat.c)", \
	  "the one host-side AT_FDCWD literal is -2 (path_mknod.rs); Linux AT_FDCWD is -100. Every other " \
	  "*at() resolves AT_FDCWD in libc by name before any import") \
	R(sol_socket, TO, NAMED, "sockopt_table", "level compared by name") \
	R(ioctl_request, TO, NAMED, "ioctl() (sys/ioctl/ioctl.c)", \
	  "FIONREAD/FIONBIO/TIOC[GS]WINSZ by name; anything else passes to fd_ioctl, which decodes the " \
	  "Linux _IOC encoding (S0 host READ) - so a Linux request number is the wire") \
	R(sa_restart, TO, IDENT, "__fbx_sa_flags (signal/sigaction.c)", \
	  "SA_RESTART/SA_NOCLDSTOP/SA_NOCLDWAIT are host literals at Linux's values (S0 READ, env.rs, process.rs)") \
	R(at_symlink_nofollow, TO, IDENT, "path_access (faccessat)", "host literal 0x100 = Linux AT_SYMLINK_NOFOLLOW; AT_EACCESS 0x200")

/* ==== the 11 struct mechanisms (S0 class-ii layouts) ===================== *
 * R(struct, MECH, "how the linux provider fills or reads it", "status")
 * A layout change is absorbed wherever libc copies field by field by name;
 * what remains is code that assumes a legacy size or a legacy-only field. */
#define FBX_CENSUS_STRUCTS(R) \
	R(stat, NAMED, "to_public_stat (sys/stat/stat_impl.h) copies __wasi_filestat_t field by field into struct stat " \
	  "(144 -> 128 bytes on wasm32, st_mode at 16)", \
	  "drops the legacy-only __st_filetype; provider build") \
	R(dirent, NAMED, "readdir writes d_ino, d_type and d_name at offsetof(struct dirent, d_name) (19 under Linux; the " \
	  "legacy struct is 16 bytes with a flexible name)", \
	  "the allocation is sized from offsetof, so the 280-byte Linux dirent needs no code; provider build") \
	R(sigset, NAMED, "the signal words are the first 64 bits of the 128-byte sigset_t (fbx_host_contract.h); sigprocmask, " \
	  "sigaction sa_mask, sigsuspend, pselect read and write __bits[0..W)", \
	  "the upper 960 bits are zero on the way out and ignored on the way in, as Linux's 64-signal kernel does") \
	R(sigaction, NAMED, "sigaction.c copies sa_handler, sa_mask, sa_flags by name (20 -> 140 bytes, sa_flags at 132)", \
	  "__fbx_sa_flags keeps its host shape (260 bytes) in both families") \
	R(posix_spawnattr, NAMED, "posix_spawn decodes its own attr (96/112 -> 336 bytes, the sigsets inside) into the " \
	  "host's signal_dispositions and fd ops", "never crosses a family boundary (design B)") \
	R(sockaddr, NAMED, "sockaddr_to_wasi/wasi_to_sockaddr use sizeof(struct sockaddr_in6/_un) by name; Linux drops the " \
	  "legacy aligned(__BIGGEST_ALIGNMENT__) (in6 32 -> 28, un 112 -> 110, storage 48 -> 128)", \
	  "the static assertions in socket_impl.h hold for Linux's layout too") \
	R(msghdr, NAMED, "recvmsg/sendmsg read msg_iov, msg_iovlen, msg_name(len), msg_flags by name; wasm64 gains musl's " \
	  "LP64 padding (48 -> 56). No import carries msg_control: sendmsg walks it as cmsghdr (riscv's, 12/16 bytes) " \
	  "and refuses a malformed header EINVAL and any well-formed one EOPNOTSUPP, sending nothing; recvmsg " \
	  "writes msg_controllen 0 (L7)", \
	  "msg_iovlen is int under musl LP64; the iovec cast to __wasi_iovec_t is layout-identical") \
	R(tm, NAMED, "strftime/mktime and friends; Linux tm has no __tm_nsec (48 -> 44 bytes on wasm32)", \
	  "any write to __tm_nsec is legacy-only; provider build") \
	R(clock_t, NAMED, "times() and clock() convert nanoseconds to clock_t ticks; clock_t is long (4 bytes) on wasm32 " \
	  "Linux, 8 in legacy, and struct tms follows", \
	  "wraps at 2^31 ticks exactly as a 32-bit Linux clock_t does") \
	R(cpu_set_t, NAMED, "sched_getaffinity/setaffinity copy CPU_SETSIZE bits (1024 under Linux, 128 legacy)", \
	  "sized by sizeof(cpu_set_t), not a literal") \
	R(siginfo, NAMED, "libc assembles siginfo_t from host scalars (S0: no host-written libc struct); si_signo/si_code/" \
	  "si_pid/si_value/si_addr by name (136 -> 128 bytes on wasm32)", \
	  "MEM (#KPQ) shipped si_addr/si_code for SIGSEGV; same fields") \
	R(sig_atomic_t, NAMED, "no code depends on its width (wasm64: 8 -> 4)", "-") \
	R(semid_ds, NAMED, "semctl IPC_STAT copies by name; time64 fields on wasm32 (IPC_TIME64 masked as F records)", \
	  "the guest-side SysV emulation fills it")

/* ==== the variadic decoders against F's fbx_variadic.h =================== *
 * R(function, decoder site, "what it reads", "agreement with F") */
#define FBX_CENSUS_VARIADIC(R) \
	R(fcntl, "cloudlibc fcntl/fcntl.c", "int for F_SETFD/F_SETFL/F_DUPFD(_CLOEXEC)/F_SETPIPE_SZ; struct flock * for " \
	  "F_GETLK/F_SETLK(W); nothing for the getters", \
	  "agrees with FBX_VA_FCNTL for every command it implements; the rest fail EINVAL without reading, as F " \
	  "requires of an unlisted command") \
	R(ioctl, "cloudlibc sys/ioctl/ioctl.c", "int * for FIONREAD, const int * for FIONBIO, struct winsize * for TIOC[GS]WINSZ; " \
	  "void * for every other request", \
	  "the default read is PTR where F says LONG (unlisted) or I32 (TIOCSIG, TIOCGPTPEER, TCSBRK(P), TCXONC, TCFLSH, " \
	  "TIOCSCTTY, TIOCMIWAIT). Same width at both widths, and the low 32 bits are the caller's int (F's " \
	  "one-trailing-argument rule), so the bytes agree; the I32 rows' upper half on wasm64 is not the caller's " \
	  "and the linux family truncates it (fbx_wire_ioctl_arg)") \
	R(open, "libc-bottom-half/sources/posix.c, at_fdcwd.c (openat)", "mode_t when O_CREAT", \
	  "F also reads it when (flags & O_TMPFILE) == O_TMPFILE. O_TMPFILE is defined under Linux; the linux family " \
	  "reads the mode for it too") \
	R(sem_open, "musl thread/sem_open.c", "mode_t, unsigned when O_CREAT", "agrees") \
	R(mq_open, "musl mq/mq_open.c", "mode_t, struct mq_attr * when O_CREAT", "agrees") \
	R(mremap, "musl mman/mremap.c", "void * when MREMAP_FIXED", "agrees (MEM #KPQ)") \
	R(ulimit, "musl legacy/ulimit.c", "long", "agrees (LONG)") \
	R(semctl, "musl ipc/semctl.c", "union semun by value", "agrees (AGG)") \
	R(clone, "musl linux/clone.c", "pid_t *, void *, pid_t *", "agrees") \
	R(prctl, "musl linux/prctl.c", "4 x unsigned long", "agrees with F's documented prototype; F's wasm64 int-literal hazard stays OPEN") \
	R(ptrace, "musl linux/ptrace.c", "pid_t, void *, void *", "agrees") \
	R(execl, "musl process/execl.c, execlp.c, execle.c", "char * to the null pointer, then execle's char **", "agrees") \
	R(syscall, "syscall() core", "per-number rows", "L5f owns the decoder; F's FBX_VA_SYSCALL/FBX_VA_FUTEX rows are its spec")

/* ==== the __fbx_* host contract against F's fbx_host_contract.h ========== *
 * R(item, "where the linux provider defines or uses it") */
#define FBX_CENSUS_CONTRACT(R) \
	R(__fbx_handler_set, "signal/sigaction.c (shared source); the extern in fbx_host_contract.h makes a drift a conflicting-types error") \
	R(__fbx_main_pthread, "libc-bottom-half/sources/__wasilibc_stack.c") \
	R(__fbx_blocked_off, "signal/sigaction.c: offsetof(struct pthread, blocked_sigmask), unsigned long[W] in both families") \
	R(__fbx_pending_off, "signal/sigaction.c: offsetof(struct pthread, pending_sigs)") \
	R(__fbx_sigsuspend_off, "signal/sigaction.c: offsetof(struct pthread, sigsuspend_tick)") \
	R(__fbx_sa_flags, "signal/sigaction.c: [_NSIG] x uint32, slot 0 = FSP1") \
	R(__fbx_terminating_sig, "signal/sigaction.c") \
	R(__fbx_disposition_gen, "signal/sigaction.c") \
	R(__fbx_sigjmp_unwinds_handlers, "signal/sigaction.c (capability export); the linux setjmp payload move keeps the guarantee") \
	R(__fbx_signal_poll, "imported from wasix_{32,64}v1, unchanged") \
	R(__fbx_sigchld_action_changed, "signal/sigaction.c, __linux__ only: imported from wasix_{32,64}v1 (firebox#HJK)") \
	R(__fbx_signal_poll_asyncify, "toolchain-inserted; libc never names it") \
	R(__fbx_signal_poll_budget, "host-appended; reserved, never defined") \
	R(__fbx_stack_guard_lo, "host-appended; reserved, never defined") \
	R(__fbx_stack_guard_len, "host-appended; reserved, never defined")

/* ==== value tables the XLATE rows are driven by ========================= *
 * M(linux_name, linux_value, wire_name). linux_value pins the frozen header:
 * fbx_wire.c asserts linux_name == linux_value, so a header drift cannot
 * silently retarget a row. */
#define FBX_MAP_address_family(M) \
	M(AF_UNIX,  1,  __WASI_ADDRESS_FAMILY_UNIX) \
	M(AF_INET,  2,  __WASI_ADDRESS_FAMILY_INET4) \
	M(AF_INET6, 10, __WASI_ADDRESS_FAMILY_INET6)

#define FBX_MAP_sock_type(M) \
	M(SOCK_STREAM,    1, __WASI_SOCK_TYPE_SOCKET_STREAM) \
	M(SOCK_DGRAM,     2, __WASI_SOCK_TYPE_SOCKET_DGRAM) \
	M(SOCK_RAW,       3, __WASI_SOCK_TYPE_SOCKET_RAW) \
	M(SOCK_SEQPACKET, 5, __WASI_SOCK_TYPE_SOCKET_SEQPACKET)
/* Linux types the wire cannot carry: ESOCKTNOSUPPORT, not EINVAL. */
#define FBX_UNSUP_sock_type(U) \
	U(SOCK_RDM,    4) \
	U(SOCK_DCCP,   6) \
	U(SOCK_PACKET, 10)

#define FBX_MAP_advice(M) \
	M(POSIX_FADV_NORMAL,     0, __WASI_ADVICE_NORMAL) \
	M(POSIX_FADV_RANDOM,     1, __WASI_ADVICE_RANDOM) \
	M(POSIX_FADV_SEQUENTIAL, 2, __WASI_ADVICE_SEQUENTIAL) \
	M(POSIX_FADV_WILLNEED,   3, __WASI_ADVICE_WILLNEED) \
	M(POSIX_FADV_DONTNEED,   4, __WASI_ADVICE_DONTNEED) \
	M(POSIX_FADV_NOREUSE,    5, __WASI_ADVICE_NOREUSE)

/* bit maps: every set Linux bit in the left column sets the wire bit */
#define FBX_MAP_dl_flags(M) \
	M(RTLD_LAZY,     1,    __WASI_DL_FLAGS_LAZY) \
	M(RTLD_NOW,      2,    __WASI_DL_FLAGS_NOW) \
	M(RTLD_NOLOAD,   4,    __WASI_DL_FLAGS_NOLOAD) \
	M(RTLD_GLOBAL,   256,  __WASI_DL_FLAGS_GLOBAL) \
	M(RTLD_NODELETE, 4096, __WASI_DL_FLAGS_NODELETE)

#define FBX_MAP_sdflags(M) \
	M(SHUT_RD,   0, __WASI_SDFLAGS_RD) \
	M(SHUT_WR,   1, __WASI_SDFLAGS_WR) \
	M(SHUT_RDWR, 2, (__WASI_SDFLAGS_RD | __WASI_SDFLAGS_WR))

#define FBX_MAP_eventfdflags(M) \
	M(EFD_SEMAPHORE, 1, __WASI_EVENTFDFLAGS_SEMAPHORE)

/* clocks the linux family adds onto an existing wire clock */
#define FBX_MAP_clockid_extra(M) \
	M(CLOCK_MONOTONIC_RAW,    4, __WASI_CLOCKID_MONOTONIC) \
	M(CLOCK_REALTIME_COARSE,  5, __WASI_CLOCKID_REALTIME) \
	M(CLOCK_MONOTONIC_COARSE, 6, __WASI_CLOCKID_MONOTONIC)

/* IDENT rows: Linux name, Linux value, wire name. fbx_wire.c asserts both
 * equalities, so an IDENT row is checked on each side. */
#define FBX_IDENT_epoll_ctl(I) \
	I(EPOLL_CTL_ADD, 1) \
	I(EPOLL_CTL_DEL, 2) \
	I(EPOLL_CTL_MOD, 3)
#define FBX_IDENT_whence(I) \
	I(SEEK_SET, 0, __WASI_WHENCE_SET) \
	I(SEEK_CUR, 1, __WASI_WHENCE_CUR) \
	I(SEEK_END, 2, __WASI_WHENCE_END)
#define FBX_IDENT_clockid(I) \
	I(CLOCK_REALTIME,           0, __WASI_CLOCKID_REALTIME) \
	I(CLOCK_MONOTONIC,          1, __WASI_CLOCKID_MONOTONIC) \
	I(CLOCK_PROCESS_CPUTIME_ID, 2, __WASI_CLOCKID_PROCESS_CPUTIME_ID) \
	I(CLOCK_THREAD_CPUTIME_ID,  3, __WASI_CLOCKID_THREAD_CPUTIME_ID)
#define FBX_IDENT_subclockflags(I) \
	I(TIMER_ABSTIME, 1, __WASI_SUBCLOCKFLAGS_SUBSCRIPTION_CLOCK_ABSTIME)
#define FBX_IDENT_signal(I) \
	I(SIGHUP, 1, __WASI_SIGNAL_HUP)       I(SIGINT, 2, __WASI_SIGNAL_INT) \
	I(SIGQUIT, 3, __WASI_SIGNAL_QUIT)     I(SIGILL, 4, __WASI_SIGNAL_ILL) \
	I(SIGTRAP, 5, __WASI_SIGNAL_TRAP)     I(SIGABRT, 6, __WASI_SIGNAL_ABRT) \
	I(SIGBUS, 7, __WASI_SIGNAL_BUS)       I(SIGFPE, 8, __WASI_SIGNAL_FPE) \
	I(SIGKILL, 9, __WASI_SIGNAL_KILL)     I(SIGUSR1, 10, __WASI_SIGNAL_USR1) \
	I(SIGSEGV, 11, __WASI_SIGNAL_SEGV)    I(SIGUSR2, 12, __WASI_SIGNAL_USR2) \
	I(SIGPIPE, 13, __WASI_SIGNAL_PIPE)    I(SIGALRM, 14, __WASI_SIGNAL_ALRM) \
	I(SIGTERM, 15, __WASI_SIGNAL_TERM)    I(SIGSTKFLT, 16, __WASI_SIGNAL_STKFLT) \
	I(SIGCHLD, 17, __WASI_SIGNAL_CHLD)    I(SIGCONT, 18, __WASI_SIGNAL_CONT) \
	I(SIGSTOP, 19, __WASI_SIGNAL_STOP)    I(SIGTSTP, 20, __WASI_SIGNAL_TSTP) \
	I(SIGTTIN, 21, __WASI_SIGNAL_TTIN)    I(SIGTTOU, 22, __WASI_SIGNAL_TTOU) \
	I(SIGURG, 23, __WASI_SIGNAL_URG)      I(SIGXCPU, 24, __WASI_SIGNAL_XCPU) \
	I(SIGXFSZ, 25, __WASI_SIGNAL_XFSZ)    I(SIGVTALRM, 26, __WASI_SIGNAL_VTALRM) \
	I(SIGPROF, 27, __WASI_SIGNAL_PROF)    I(SIGWINCH, 28, __WASI_SIGNAL_WINCH) \
	I(SIGPOLL, 29, __WASI_SIGNAL_POLL)    I(SIGPWR, 30, __WASI_SIGNAL_PWR) \
	I(SIGSYS, 31, __WASI_SIGNAL_SYS)
#define FBX_IDENT_sock_proto(I) \
	I(IPPROTO_IP, 0, __WASI_SOCK_PROTO_IP)     I(IPPROTO_ICMP, 1, __WASI_SOCK_PROTO_ICMP) \
	I(IPPROTO_TCP, 6, __WASI_SOCK_PROTO_TCP)   I(IPPROTO_UDP, 17, __WASI_SOCK_PROTO_UDP) \
	I(IPPROTO_IPV6, 41, __WASI_SOCK_PROTO_IPV6) I(IPPROTO_ICMPV6, 58, __WASI_SOCK_PROTO_ICMPV6) \
	I(IPPROTO_SCTP, 132, __WASI_SOCK_PROTO_SCTP) I(IPPROTO_RAW, 255, __WASI_SOCK_PROTO_PROTO_RAW) \
	I(IPPROTO_MPTCP, 262, __WASI_SOCK_PROTO_MPTCP)

/* errno: WASI name -> Linux name. The 77 Linux-named rows are the legacy
 * __FBX_ERRNO_MAP's; the last four are the linux family's answers for the
 * names Linux does not have. */
#define FBX_MAP_errno(M) \
	M(2BIG, E2BIG) M(ACCES, EACCES) M(ADDRINUSE, EADDRINUSE) M(ADDRNOTAVAIL, EADDRNOTAVAIL) \
	M(AFNOSUPPORT, EAFNOSUPPORT) M(AGAIN, EAGAIN) M(ALREADY, EALREADY) M(BADF, EBADF) \
	M(BADMSG, EBADMSG) M(BUSY, EBUSY) M(CANCELED, ECANCELED) M(CHILD, ECHILD) \
	M(CONNABORTED, ECONNABORTED) M(CONNREFUSED, ECONNREFUSED) M(CONNRESET, ECONNRESET) \
	M(DEADLK, EDEADLK) M(DESTADDRREQ, EDESTADDRREQ) M(DOM, EDOM) M(DQUOT, EDQUOT) \
	M(EXIST, EEXIST) M(FAULT, EFAULT) M(FBIG, EFBIG) M(HOSTUNREACH, EHOSTUNREACH) \
	M(IDRM, EIDRM) M(ILSEQ, EILSEQ) M(INPROGRESS, EINPROGRESS) M(INTR, EINTR) \
	M(INVAL, EINVAL) M(IO, EIO) M(ISCONN, EISCONN) M(ISDIR, EISDIR) M(LOOP, ELOOP) \
	M(MFILE, EMFILE) M(MLINK, EMLINK) M(MSGSIZE, EMSGSIZE) M(MULTIHOP, EMULTIHOP) \
	M(NAMETOOLONG, ENAMETOOLONG) M(NETDOWN, ENETDOWN) M(NETRESET, ENETRESET) \
	M(NETUNREACH, ENETUNREACH) M(NFILE, ENFILE) M(NOBUFS, ENOBUFS) M(NODEV, ENODEV) \
	M(NOENT, ENOENT) M(NOEXEC, ENOEXEC) M(NOLCK, ENOLCK) M(NOLINK, ENOLINK) \
	M(NOMEM, ENOMEM) M(NOMSG, ENOMSG) M(NOPROTOOPT, ENOPROTOOPT) M(NOSPC, ENOSPC) \
	M(NOSYS, ENOSYS) M(NOTCONN, ENOTCONN) M(NOTDIR, ENOTDIR) M(NOTEMPTY, ENOTEMPTY) \
	M(NOTRECOVERABLE, ENOTRECOVERABLE) M(NOTSOCK, ENOTSOCK) M(NOTSUP, ENOTSUP) \
	M(NOTTY, ENOTTY) M(NXIO, ENXIO) M(OVERFLOW, EOVERFLOW) M(OWNERDEAD, EOWNERDEAD) \
	M(PERM, EPERM) M(PIPE, EPIPE) M(PROTO, EPROTO) M(PROTONOSUPPORT, EPROTONOSUPPORT) \
	M(PROTOTYPE, EPROTOTYPE) M(RANGE, ERANGE) M(ROFS, EROFS) M(SPIPE, ESPIPE) \
	M(SRCH, ESRCH) M(STALE, ESTALE) M(TIMEDOUT, ETIMEDOUT) M(TXTBSY, ETXTBSY) \
	M(XDEV, EXDEV) M(SHUTDOWN, ESHUTDOWN) \
	M(NOTCAPABLE, EPERM) M(MEMVIOLATION, EFAULT) M(UNKNOWN, EIO) M(PENDING, EAGAIN)

#endif
