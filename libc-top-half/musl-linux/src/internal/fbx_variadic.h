/*
 * firebox#B16 F: the linux family's per-command variadic table. FROZEN.
 *
 * WHY A TABLE. On every native Linux arch a variadic int and a variadic
 * pointer or long both travel in a register-sized slot, so a callee that reads
 * `unsigned long` gets the right low bits whatever the caller wrote. The
 * WebAssembly C ABI has no slots. Each variadic argument is stored in a memory
 * buffer at its own size and alignment (int: 4 bytes; pointer, long and size_t:
 * 4 on wasm32 and 8 on wasm64), and aggregates are passed by pointer (MEASURED,
 * clang 22: `union semun` goes `byval`, as a pointer). A callee therefore has to
 * read exactly the type the caller wrote. For a function whose trailing
 * arguments depend on a command or a flag, that type is a property of the
 * command, and this file records it. On wasm32 the only difference that
 * matters is aggregate passing; on wasm64 the int-vs-pointer width matters too.
 *
 * HOW TO READ IT. Each table is an X-macro. A decoder defines X and expands
 * the table into `case` labels, so a duplicated or undefined name is a compile
 * error in the decoder (see the consumer note at the end). Argument kinds:
 *
 *   NONE  no argument; nothing is read
 *   I32   a 4-byte integer: int, unsigned, mode_t, pid_t
 *         (va_arg(ap, int) or its unsigned twin)
 *   LONG  a pointer-width integer: long, unsigned long, size_t
 *   PTR   a pointer
 *   WORD  a pointer-width slot that carries a 32-bit value (futex val2):
 *         read va_arg(ap, unsigned long) and keep the low 32 bits. That is
 *         correct whether the caller wrote an int or a long. A 4-byte int is
 *         followed by padding up to the next 8-aligned pointer, so the read
 *         stays in step.
 *   AGG   an aggregate, read as its own type (va_arg(ap, union semun))
 *
 * When ONE argument trails the fixed ones, the low 32 bits of a pointer-width
 * read are always the caller's int (little-endian, first argument at offset
 * 0). That is why a request this file does not list is passed through as
 * LONG, the kernel's own `unsigned long arg`.
 *
 * FROZEN means that existing rows do not change. Rows may be ADDED: a new
 * fcntl command, an ioctl request the libc starts interpreting, or a syscall()
 * number the provider starts implementing. An added row must carry the
 * kernel prototype's types.
 *
 * Names are the frozen linux-family headers' (<fcntl.h>, <sys/ioctl.h>,
 * <sys/sem.h>, <sys/mman.h>, <sched.h>, <ulimit.h>, <sys/syscall.h>) plus
 * <linux/futex.h> for the futex ops.
 */
#ifndef FBX_VARIADIC_H
#define FBX_VARIADIC_H

/* ---- fcntl(int fd, int cmd, ...): one trailing argument, by command ------
 * Every F_* command the frozen <fcntl.h> defines. The kinds follow Linux
 * fs/fcntl.c do_fcntl(): `argi = (int)arg` commands are I32; the lock, owner
 * and hint commands take pointers. A command not listed fails EINVAL without
 * reading, as on Linux. */
#define FBX_VA_FCNTL(X) \
	X(F_DUPFD,            I32,  int) \
	X(F_GETFD,            NONE, void) \
	X(F_SETFD,            I32,  int) \
	X(F_GETFL,            NONE, void) \
	X(F_SETFL,            I32,  int) \
	X(F_GETLK,            PTR,  struct flock *) \
	X(F_SETLK,            PTR,  struct flock *) \
	X(F_SETLKW,           PTR,  struct flock *) \
	X(F_SETOWN,           I32,  int) \
	X(F_GETOWN,           NONE, void) \
	X(F_SETSIG,           I32,  int) \
	X(F_GETSIG,           NONE, void) \
	X(F_SETOWN_EX,        PTR,  struct f_owner_ex *) \
	X(F_GETOWN_EX,        PTR,  struct f_owner_ex *) \
	X(F_GETOWNER_UIDS,    PTR,  uid_t *) \
	X(F_OFD_GETLK,        PTR,  struct flock *) \
	X(F_OFD_SETLK,        PTR,  struct flock *) \
	X(F_OFD_SETLKW,       PTR,  struct flock *) \
	X(F_SETLEASE,         I32,  int) \
	X(F_GETLEASE,         NONE, void) \
	X(F_NOTIFY,           I32,  int) \
	X(F_CANCELLK,         NONE, void) \
	X(F_DUPFD_CLOEXEC,    I32,  int) \
	X(F_SETPIPE_SZ,       I32,  int) \
	X(F_GETPIPE_SZ,       NONE, void) \
	X(F_ADD_SEALS,        I32,  int) \
	X(F_GET_SEALS,        NONE, void) \
	X(F_GET_RW_HINT,      PTR,  uint64_t *) \
	X(F_SET_RW_HINT,      PTR,  uint64_t *) \
	X(F_GET_FILE_RW_HINT, PTR,  uint64_t *) \
	X(F_SET_FILE_RW_HINT, PTR,  uint64_t *)

/* ---- ioctl(int fd, int req, ...): one trailing argument, by request ------
 * Every request the frozen <sys/ioctl.h> (bits/ioctl.h included) defines,
 * classified by what Linux's tty, pty and socket ioctl handlers do with
 * `arg`. The I32 rows pass a VALUE, although several look like pointer
 * requests: TIOCSIG is _IOW-encoded but pty_signal() takes `(int)arg`, and
 * TIOCGPTPEER takes its open flags by value. Aliases (TIOCINQ = FIONREAD,
 * SIOGIFINDEX = SIOCGIFINDEX) are not repeated. SIOCDEVPRIVATE and
 * SIOCPROTOPRIVATE name the base of a 16-request range; the whole range is
 * PTR.
 *
 * A request NOT listed (device ioctls from <sys/mount.h>, <sys/mtio.h>,
 * <scsi/sg.h>, or any number a program builds itself) is read as LONG and
 * handed to the substrate unchanged. Its device driver owns the
 * interpretation, exactly as the kernel's does. */
#define FBX_VA_IOCTL(X) \
	X(TCGETS,          PTR,  struct termios *) \
	X(TCSETS,          PTR,  const struct termios *) \
	X(TCSETSW,         PTR,  const struct termios *) \
	X(TCSETSF,         PTR,  const struct termios *) \
	X(TCGETA,          PTR,  struct termio *) \
	X(TCSETA,          PTR,  const struct termio *) \
	X(TCSETAW,         PTR,  const struct termio *) \
	X(TCSETAF,         PTR,  const struct termio *) \
	X(TCSBRK,          I32,  int) \
	X(TCXONC,          I32,  int) \
	X(TCFLSH,          I32,  int) \
	X(TIOCEXCL,        NONE, void) \
	X(TIOCNXCL,        NONE, void) \
	X(TIOCSCTTY,       I32,  int) \
	X(TIOCGPGRP,       PTR,  pid_t *) \
	X(TIOCSPGRP,       PTR,  const pid_t *) \
	X(TIOCOUTQ,        PTR,  int *) \
	X(TIOCSTI,         PTR,  const char *) \
	X(TIOCGWINSZ,      PTR,  struct winsize *) \
	X(TIOCSWINSZ,      PTR,  const struct winsize *) \
	X(TIOCMGET,        PTR,  int *) \
	X(TIOCMBIS,        PTR,  const int *) \
	X(TIOCMBIC,        PTR,  const int *) \
	X(TIOCMSET,        PTR,  const int *) \
	X(TIOCGSOFTCAR,    PTR,  int *) \
	X(TIOCSSOFTCAR,    PTR,  const int *) \
	X(FIONREAD,        PTR,  int *) \
	X(TIOCLINUX,       PTR,  char *) \
	X(TIOCCONS,        NONE, void) \
	X(TIOCGSERIAL,     PTR,  struct serial_struct *) \
	X(TIOCSSERIAL,     PTR,  const struct serial_struct *) \
	X(TIOCPKT,         PTR,  const int *) \
	X(FIONBIO,         PTR,  const int *) \
	X(TIOCNOTTY,       NONE, void) \
	X(TIOCSETD,        PTR,  const int *) \
	X(TIOCGETD,        PTR,  int *) \
	X(TCSBRKP,         I32,  int) \
	X(TIOCSBRK,        NONE, void) \
	X(TIOCCBRK,        NONE, void) \
	X(TIOCGSID,        PTR,  pid_t *) \
	X(TIOCGRS485,      PTR,  struct serial_rs485 *) \
	X(TIOCSRS485,      PTR,  struct serial_rs485 *) \
	X(TIOCGPTN,        PTR,  unsigned *) \
	X(TIOCSPTLCK,      PTR,  const int *) \
	X(TIOCGDEV,        PTR,  unsigned *) \
	X(TCGETX,          PTR,  struct termiox *) \
	X(TCSETX,          PTR,  const struct termiox *) \
	X(TCSETXF,         PTR,  const struct termiox *) \
	X(TCSETXW,         PTR,  const struct termiox *) \
	X(TIOCSIG,         I32,  int) \
	X(TIOCVHANGUP,     NONE, void) \
	X(TIOCGPKT,        PTR,  int *) \
	X(TIOCGPTLCK,      PTR,  int *) \
	X(TIOCGEXCL,       PTR,  int *) \
	X(TIOCGPTPEER,     I32,  int) \
	X(TIOCGISO7816,    PTR,  struct serial_iso7816 *) \
	X(TIOCSISO7816,    PTR,  struct serial_iso7816 *) \
	X(FIONCLEX,        NONE, void) \
	X(FIOCLEX,         NONE, void) \
	X(FIOASYNC,        PTR,  const int *) \
	X(TIOCSERCONFIG,   NONE, void) \
	X(TIOCSERGWILD,    PTR,  int *) \
	X(TIOCSERSWILD,    PTR,  const int *) \
	X(TIOCGLCKTRMIOS,  PTR,  struct termios *) \
	X(TIOCSLCKTRMIOS,  PTR,  const struct termios *) \
	X(TIOCSERGSTRUCT,  PTR,  void *) \
	X(TIOCSERGETLSR,   PTR,  unsigned *) \
	X(TIOCSERGETMULTI, PTR,  void *) \
	X(TIOCSERSETMULTI, PTR,  const void *) \
	X(TIOCMIWAIT,      I32,  int) \
	X(TIOCGICOUNT,     PTR,  struct serial_icounter_struct *) \
	X(FIOQSIZE,        PTR,  long long *) \
	X(FIOSETOWN,       PTR,  const int *) \
	X(SIOCSPGRP,       PTR,  const int *) \
	X(FIOGETOWN,       PTR,  int *) \
	X(SIOCGPGRP,       PTR,  int *) \
	X(SIOCATMARK,      PTR,  int *) \
	X(SIOCGSTAMP,      PTR,  struct timeval *) \
	X(SIOCGSTAMPNS,    PTR,  struct timespec *) \
	X(SIOCADDRT,       PTR,  struct rtentry *) \
	X(SIOCDELRT,       PTR,  struct rtentry *) \
	X(SIOCRTMSG,       PTR,  void *) \
	X(SIOCGIFNAME,     PTR,  struct ifreq *) \
	X(SIOCSIFLINK,     PTR,  struct ifreq *) \
	X(SIOCGIFCONF,     PTR,  struct ifconf *) \
	X(SIOCGIFFLAGS,    PTR,  struct ifreq *) \
	X(SIOCSIFFLAGS,    PTR,  struct ifreq *) \
	X(SIOCGIFADDR,     PTR,  struct ifreq *) \
	X(SIOCSIFADDR,     PTR,  struct ifreq *) \
	X(SIOCGIFDSTADDR,  PTR,  struct ifreq *) \
	X(SIOCSIFDSTADDR,  PTR,  struct ifreq *) \
	X(SIOCGIFBRDADDR,  PTR,  struct ifreq *) \
	X(SIOCSIFBRDADDR,  PTR,  struct ifreq *) \
	X(SIOCGIFNETMASK,  PTR,  struct ifreq *) \
	X(SIOCSIFNETMASK,  PTR,  struct ifreq *) \
	X(SIOCGIFMETRIC,   PTR,  struct ifreq *) \
	X(SIOCSIFMETRIC,   PTR,  struct ifreq *) \
	X(SIOCGIFMEM,      PTR,  struct ifreq *) \
	X(SIOCSIFMEM,      PTR,  struct ifreq *) \
	X(SIOCGIFMTU,      PTR,  struct ifreq *) \
	X(SIOCSIFMTU,      PTR,  struct ifreq *) \
	X(SIOCSIFNAME,     PTR,  struct ifreq *) \
	X(SIOCSIFHWADDR,   PTR,  struct ifreq *) \
	X(SIOCGIFENCAP,    PTR,  struct ifreq *) \
	X(SIOCSIFENCAP,    PTR,  struct ifreq *) \
	X(SIOCGIFHWADDR,   PTR,  struct ifreq *) \
	X(SIOCGIFSLAVE,    PTR,  struct ifreq *) \
	X(SIOCSIFSLAVE,    PTR,  struct ifreq *) \
	X(SIOCADDMULTI,    PTR,  struct ifreq *) \
	X(SIOCDELMULTI,    PTR,  struct ifreq *) \
	X(SIOCGIFINDEX,    PTR,  struct ifreq *) \
	X(SIOCSIFPFLAGS,   PTR,  struct ifreq *) \
	X(SIOCGIFPFLAGS,   PTR,  struct ifreq *) \
	X(SIOCDIFADDR,     PTR,  struct ifreq *) \
	X(SIOCSIFHWBROADCAST, PTR, struct ifreq *) \
	X(SIOCGIFCOUNT,    PTR,  struct ifreq *) \
	X(SIOCGIFBR,       PTR,  void *) \
	X(SIOCSIFBR,       PTR,  void *) \
	X(SIOCGIFTXQLEN,   PTR,  struct ifreq *) \
	X(SIOCSIFTXQLEN,   PTR,  struct ifreq *) \
	X(SIOCDARP,        PTR,  struct arpreq *) \
	X(SIOCGARP,        PTR,  struct arpreq *) \
	X(SIOCSARP,        PTR,  struct arpreq *) \
	X(SIOCDRARP,       PTR,  struct arpreq *) \
	X(SIOCGRARP,       PTR,  struct arpreq *) \
	X(SIOCSRARP,       PTR,  struct arpreq *) \
	X(SIOCGIFMAP,      PTR,  struct ifreq *) \
	X(SIOCSIFMAP,      PTR,  struct ifreq *) \
	X(SIOCADDDLCI,     PTR,  void *) \
	X(SIOCDELDLCI,     PTR,  void *) \
	X(SIOCDEVPRIVATE,  PTR,  struct ifreq *) \
	X(SIOCPROTOPRIVATE, PTR, void *)

/* ---- the flag-conditioned trailing arguments ------------------------------
 * X(function, condition, kind1, type1, kind2, type2). `condition` is a C
 * expression over `flags`, which names the function's last fixed int
 * parameter. The arguments are read in order, and only when the condition
 * holds.
 *
 *   open/openat  (..., int flags, ...)     mode when O_CREAT, or when
 *                                          (flags & O_TMPFILE) == O_TMPFILE
 *   sem_open     (name, int oflag, ...)    mode, value when O_CREAT
 *   mq_open      (name, int oflag, ...)    mode, attr when O_CREAT
 *   mremap       (old, olen, nlen, int flags, ...)
 *                                          new_address when MREMAP_FIXED
 *   ulimit       (int cmd, ...)            newlimit when UL_SETFSIZE
 */
#define FBX_VA_FLAGGED(X) \
	X(open,     ((flags) & O_CREAT) || ((flags) & O_TMPFILE) == O_TMPFILE, I32, mode_t, NONE, void) \
	X(openat,   ((flags) & O_CREAT) || ((flags) & O_TMPFILE) == O_TMPFILE, I32, mode_t, NONE, void) \
	X(sem_open, ((flags) & O_CREAT),      I32,  mode_t, I32,  unsigned) \
	X(mq_open,  ((flags) & O_CREAT),      I32,  mode_t, PTR,  struct mq_attr *) \
	X(mremap,   ((flags) & MREMAP_FIXED), PTR,  void *, NONE, void) \
	X(ulimit,   ((flags) == UL_SETFSIZE), LONG, long,   NONE, void)

/* ---- semctl(int id, int num, int cmd, ...): the semun union, by command --
 * `union semun` is an AGGREGATE and travels by pointer under the wasm C ABI.
 * POSIX requires the caller to pass the union. A caller that passes a bare int
 * or pointer works on register-passing Linux arches but cannot work here (the
 * callee cannot tell a value from a pointer to the union). That is a property
 * of the wasm C ABI, not a libc choice; the decoder reads the union.
 * The commands are musl 1.2.6 semctl.c's set. IPC_STAT, SEM_STAT and
 * SEM_STAT_ANY carry IPC_TIME64 on wasm32 (riscv32 values). The decoder masks
 * it before the switch, as musl does. Every other command reads nothing. */
#define FBX_VA_SEMCTL(X) \
	X(SETVAL,       AGG, union semun) \
	X(GETALL,       AGG, union semun) \
	X(SETALL,       AGG, union semun) \
	X(IPC_SET,      AGG, union semun) \
	X(IPC_INFO,     AGG, union semun) \
	X(SEM_INFO,     AGG, union semun) \
	X(IPC_STAT_BASE,     AGG, union semun) \
	X(SEM_STAT_BASE,     AGG, union semun) \
	X(SEM_STAT_ANY_BASE, AGG, union semun)
/* The _BASE spellings are the cmd values with IPC_TIME64 masked off.
 * IPC_TIME64 is musl's internal src/ipc/ipc.h definition, repeated here so the
 * table does not depend on that file. */
#ifndef IPC_TIME64
#define IPC_TIME64 (IPC_STAT & 0x100)
#endif
#define IPC_STAT_BASE     (IPC_STAT & ~IPC_TIME64)
#define SEM_STAT_BASE     (SEM_STAT & ~IPC_TIME64)
#define SEM_STAT_ANY_BASE (SEM_STAT_ANY & ~IPC_TIME64)

/* ---- the fixed trailing lists ----------------------------------------------
 *   clone(fn, stack, int flags, void *arg, ...)
 *       pid_t *ptid, void *tls, pid_t *ctid: positional PTRs. ptid is used
 *       under CLONE_PIDFD|CLONE_PARENT_SETTID, tls under CLONE_SETTLS, and
 *       ctid under CLONE_CHILD_SETTID|CLONE_CHILD_CLEARTID. A decoder reads
 *       the prefix up to the last argument its flags use. All three are
 *       pointer-width, so a prefix is always in step.
 *   prctl(int op, ...)
 *       4 x LONG (unsigned long arg2..arg5), the documented prototype, as musl
 *       reads it. OPEN (not frozen): on wasm64 a caller that writes int
 *       literals for arg2..arg5 (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0)) is
 *       misread, and only a per-op arity row or a toolchain change can make
 *       that work. It is undefined on Linux too; it works there because of
 *       registers.
 *   ptrace(int req, ...)
 *       pid_t pid (I32), void *addr (PTR), void *data (PTR), as musl reads them.
 *   execl/execlp(path, arg0, ...), execle(path, arg0, ..., envp)
 *       PTRs up to and including the (char *)0 terminator, then execle's
 *       char *const envp[]. POSIX requires the terminator to be a null
 *       POINTER. A bare 0 is a 4-byte int on wasm64 and is not one.
 *   makecontext(ucp, fn, int argc, ...)
 *       argc x I32 (POSIX: the arguments are ints).
 *   printf/scanf/syslog/err/strfmon families: format-directed, standard C.
 */

/* ---- syscall(long number, ...): the argument list, by number --------------
 * Six columns, NONE-padded, with the kernel prototype's types. A number with
 * no row is not implemented by syscall(): it fails -1/ENOSYS and reads
 * nothing, as Linux does for a number it lacks. Adding a number means adding
 * its row (L5f). SYS_futex is decoded per operation by FBX_VA_FUTEX below.
 * On wasm32 SYS_futex is __NR_futex_time64 (422) with a 64-bit-time timespec
 * (riscv32 values), so SYS_futex_time64 is the same row and is not repeated.
 * sendfile is SYS_sendfile64 on wasm32 and SYS_sendfile on wasm64, both 71,
 * with an off_t * (64-bit) at both widths. */
#ifdef SYS_sendfile64
#define FBX_SYS_SENDFILE SYS_sendfile64
#else
#define FBX_SYS_SENDFILE SYS_sendfile
#endif
/* firebox#B67: the other numbers with two spellings. wasm32 (riscv32) has only
 * the 64-bit-time and 64-bit-offset calls, under their _time64 / 64 / mmap2
 * names; wasm64 (riscv64) has the plain ones. Each pair takes the same
 * structs as the libc functions of this family (64-bit time_t and off_t at
 * both widths), so one row and one case serve both. mmap2 takes its offset
 * in 4096-byte units, which the decoder converts. close_range (436) is the
 * same number on every arch, and the frozen riscv32 table stops short of it. */
#ifdef SYS_fcntl64
#define FBX_SYS_FCNTL SYS_fcntl64
#else
#define FBX_SYS_FCNTL SYS_fcntl
#endif
#ifdef SYS_mmap2
#define FBX_SYS_MMAP SYS_mmap2
#else
#define FBX_SYS_MMAP SYS_mmap
#endif
#ifdef SYS_pselect6_time64
#define FBX_SYS_PSELECT6 SYS_pselect6_time64
#define FBX_SYS_PPOLL SYS_ppoll_time64
#define FBX_SYS_TIMERFD_SETTIME SYS_timerfd_settime64
#define FBX_SYS_TIMERFD_GETTIME SYS_timerfd_gettime64
#define FBX_SYS_UTIMENSAT SYS_utimensat_time64
#define FBX_SYS_CLOCK_SETTIME SYS_clock_settime64
#define FBX_SYS_CLOCK_GETTIME SYS_clock_gettime64
#define FBX_SYS_CLOCK_GETRES SYS_clock_getres_time64
#define FBX_SYS_CLOCK_NANOSLEEP SYS_clock_nanosleep_time64
#define FBX_SYS_SCHED_RR_GET_INTERVAL SYS_sched_rr_get_interval_time64
#define FBX_SYS_RT_SIGTIMEDWAIT SYS_rt_sigtimedwait_time64
#define FBX_SYS_CLOCK_ADJTIME SYS_clock_adjtime64
#define FBX_SYS_SEMTIMEDOP SYS_semtimedop_time64
#define FBX_SYS_RECVMMSG SYS_recvmmsg_time64
#else
#define FBX_SYS_PSELECT6 SYS_pselect6
#define FBX_SYS_PPOLL SYS_ppoll
#define FBX_SYS_TIMERFD_SETTIME SYS_timerfd_settime
#define FBX_SYS_TIMERFD_GETTIME SYS_timerfd_gettime
#define FBX_SYS_UTIMENSAT SYS_utimensat
#define FBX_SYS_CLOCK_SETTIME SYS_clock_settime
#define FBX_SYS_CLOCK_GETTIME SYS_clock_gettime
#define FBX_SYS_CLOCK_GETRES SYS_clock_getres
#define FBX_SYS_CLOCK_NANOSLEEP SYS_clock_nanosleep
#define FBX_SYS_SCHED_RR_GET_INTERVAL SYS_sched_rr_get_interval
#define FBX_SYS_RT_SIGTIMEDWAIT SYS_rt_sigtimedwait
#define FBX_SYS_CLOCK_ADJTIME SYS_clock_adjtime
#define FBX_SYS_SEMTIMEDOP SYS_semtimedop
#define FBX_SYS_RECVMMSG SYS_recvmmsg
#endif
#ifdef SYS_close_range
#define FBX_SYS_CLOSE_RANGE SYS_close_range
#else
#define FBX_SYS_CLOSE_RANGE 436
#endif
#define FBX_VA_SYSCALL_L5F(X) \
	X(SYS_gettid,          NONE, NONE, NONE, NONE, NONE, NONE) \
	X(SYS_getrandom,       PTR,  LONG, I32,  NONE, NONE, NONE) \
	X(SYS_statx,           I32,  PTR,  I32,  I32,  PTR,  NONE) \
	X(SYS_copy_file_range, I32,  PTR,  I32,  PTR,  LONG, I32)  \
	X(FBX_SYS_SENDFILE,    I32,  I32,  PTR,  LONG, NONE, NONE) \
	X(SYS_futex,           PTR,  I32,  NONE, NONE, NONE, NONE)
/* firebox#B67: every further number whose call the provider has (src/fbx/
 * syscall.c says, per number, how it is answered). Rows whose trailing
 * arguments depend on an earlier one list the fixed prefix only, as SYS_futex
 * does; the decoder reads the rest from the same list:
 *   SYS_openat     mode, by FBX_VA_FLAGGED's openat condition
 *   SYS_fcntl(64)  arg, by FBX_VA_FCNTL
 *   SYS_ioctl      arg, by FBX_VA_IOCTL (an unlisted request: LONG)
 *   SYS_mremap     new_address, by FBX_VA_FLAGGED's mremap condition
 * A loff_t is one LONG on wasm64. On wasm32 it is two LONGs, (lo, hi), in
 * argument order with no alignment padding: riscv32's convention, whose
 * numbers these are, and what arch/wasm32/syscall_arch.h's __SYSCALL_LL_E/_O
 * write (firebox#B67). The numbers that split their offset by name
 * (_llseek's offset_high/offset_low, preadv's pos_l/pos_h) follow their own
 * prototypes. The width-specific rows are FBX_VA_SYSCALL_WIDTH below. */
#define FBX_VA_SYSCALL_COMMON(X) \
	X(SYS_setxattr,          PTR,  PTR,  PTR,  LONG, I32,  NONE) \
	X(SYS_lsetxattr,         PTR,  PTR,  PTR,  LONG, I32,  NONE) \
	X(SYS_fsetxattr,         I32,  PTR,  PTR,  LONG, I32,  NONE) \
	X(SYS_getxattr,          PTR,  PTR,  PTR,  LONG, NONE, NONE) \
	X(SYS_lgetxattr,         PTR,  PTR,  PTR,  LONG, NONE, NONE) \
	X(SYS_fgetxattr,         I32,  PTR,  PTR,  LONG, NONE, NONE) \
	X(SYS_listxattr,         PTR,  PTR,  LONG, NONE, NONE, NONE) \
	X(SYS_llistxattr,        PTR,  PTR,  LONG, NONE, NONE, NONE) \
	X(SYS_flistxattr,        I32,  PTR,  LONG, NONE, NONE, NONE) \
	X(SYS_removexattr,       PTR,  PTR,  NONE, NONE, NONE, NONE) \
	X(SYS_lremovexattr,      PTR,  PTR,  NONE, NONE, NONE, NONE) \
	X(SYS_fremovexattr,      I32,  PTR,  NONE, NONE, NONE, NONE) \
	X(SYS_getcwd,            PTR,  LONG, NONE, NONE, NONE, NONE) \
	X(SYS_eventfd2,          I32,  I32,  NONE, NONE, NONE, NONE) \
	X(SYS_epoll_create1,     I32,  NONE, NONE, NONE, NONE, NONE) \
	X(SYS_epoll_ctl,         I32,  I32,  I32,  PTR,  NONE, NONE) \
	X(SYS_epoll_pwait,       I32,  PTR,  I32,  I32,  PTR,  LONG) \
	X(SYS_dup,               I32,  NONE, NONE, NONE, NONE, NONE) \
	X(SYS_dup3,              I32,  I32,  I32,  NONE, NONE, NONE) \
	X(FBX_SYS_FCNTL,         I32,  I32,  NONE, NONE, NONE, NONE) \
	X(SYS_inotify_init1,     I32,  NONE, NONE, NONE, NONE, NONE) \
	X(SYS_inotify_add_watch, I32,  PTR,  I32,  NONE, NONE, NONE) \
	X(SYS_inotify_rm_watch,  I32,  I32,  NONE, NONE, NONE, NONE) \
	X(SYS_ioctl,             I32,  I32,  NONE, NONE, NONE, NONE) \
	X(SYS_flock,             I32,  I32,  NONE, NONE, NONE, NONE) \
	X(SYS_mknodat,           I32,  PTR,  I32,  I32,  NONE, NONE) \
	X(SYS_mkdirat,           I32,  PTR,  I32,  NONE, NONE, NONE) \
	X(SYS_unlinkat,          I32,  PTR,  I32,  NONE, NONE, NONE) \
	X(SYS_symlinkat,         PTR,  I32,  PTR,  NONE, NONE, NONE) \
	X(SYS_linkat,            I32,  PTR,  I32,  PTR,  I32,  NONE) \
	X(SYS_umount2,           PTR,  I32,  NONE, NONE, NONE, NONE) \
	X(SYS_mount,             PTR,  PTR,  PTR,  LONG, PTR,  NONE) \
	X(SYS_faccessat,         I32,  PTR,  I32,  NONE, NONE, NONE) \
	X(SYS_chdir,             PTR,  NONE, NONE, NONE, NONE, NONE) \
	X(SYS_fchdir,            I32,  NONE, NONE, NONE, NONE, NONE) \
	X(SYS_chroot,            PTR,  NONE, NONE, NONE, NONE, NONE) \
	X(SYS_fchmod,            I32,  I32,  NONE, NONE, NONE, NONE) \
	X(SYS_fchmodat,          I32,  PTR,  I32,  NONE, NONE, NONE) \
	X(SYS_fchownat,          I32,  PTR,  I32,  I32,  I32,  NONE) \
	X(SYS_fchown,            I32,  I32,  I32,  NONE, NONE, NONE) \
	X(SYS_openat,            I32,  PTR,  I32,  NONE, NONE, NONE) \
	X(SYS_close,             I32,  NONE, NONE, NONE, NONE, NONE) \
	X(SYS_vhangup,           NONE, NONE, NONE, NONE, NONE, NONE) \
	X(SYS_pipe2,             PTR,  I32,  NONE, NONE, NONE, NONE) \
	X(SYS_quotactl,          I32,  PTR,  I32,  PTR,  NONE, NONE) \
	X(SYS_getdents64,        I32,  PTR,  LONG, NONE, NONE, NONE) \
	X(SYS_read,              I32,  PTR,  LONG, NONE, NONE, NONE) \
	X(SYS_write,             I32,  PTR,  LONG, NONE, NONE, NONE) \
	X(SYS_readv,             I32,  PTR,  I32,  NONE, NONE, NONE) \
	X(SYS_writev,            I32,  PTR,  I32,  NONE, NONE, NONE) \
	X(SYS_preadv,            I32,  PTR,  I32,  LONG, LONG, NONE) \
	X(SYS_pwritev,           I32,  PTR,  I32,  LONG, LONG, NONE) \
	X(SYS_preadv2,           I32,  PTR,  I32,  LONG, LONG, I32)  \
	X(SYS_pwritev2,          I32,  PTR,  I32,  LONG, LONG, I32)  \
	X(FBX_SYS_PSELECT6,      I32,  PTR,  PTR,  PTR,  PTR,  PTR)  \
	X(FBX_SYS_PPOLL,         PTR,  I32,  PTR,  PTR,  LONG, NONE) \
	X(SYS_signalfd4,         I32,  PTR,  LONG, I32,  NONE, NONE) \
	X(SYS_vmsplice,          I32,  PTR,  LONG, I32,  NONE, NONE) \
	X(SYS_splice,            I32,  PTR,  I32,  PTR,  LONG, I32)  \
	X(SYS_tee,               I32,  I32,  LONG, I32,  NONE, NONE) \
	X(SYS_readlinkat,        I32,  PTR,  PTR,  I32,  NONE, NONE) \
	X(SYS_sync,              NONE, NONE, NONE, NONE, NONE, NONE) \
	X(SYS_fsync,             I32,  NONE, NONE, NONE, NONE, NONE) \
	X(SYS_fdatasync,         I32,  NONE, NONE, NONE, NONE, NONE) \
	X(SYS_timerfd_create,    I32,  I32,  NONE, NONE, NONE, NONE) \
	X(FBX_SYS_TIMERFD_SETTIME, I32, I32, PTR,  PTR,  NONE, NONE) \
	X(FBX_SYS_TIMERFD_GETTIME, I32, PTR, NONE, NONE, NONE, NONE) \
	X(FBX_SYS_UTIMENSAT,     I32,  PTR,  PTR,  I32,  NONE, NONE) \
	X(SYS_acct,              PTR,  NONE, NONE, NONE, NONE, NONE) \
	X(SYS_personality,       I32,  NONE, NONE, NONE, NONE, NONE) \
	X(SYS_exit,              I32,  NONE, NONE, NONE, NONE, NONE) \
	X(SYS_exit_group,        I32,  NONE, NONE, NONE, NONE, NONE) \
	X(SYS_waitid,            I32,  I32,  PTR,  I32,  PTR,  NONE) \
	X(SYS_unshare,           I32,  NONE, NONE, NONE, NONE, NONE) \
	X(SYS_getitimer,         I32,  PTR,  NONE, NONE, NONE, NONE) \
	X(SYS_setitimer,         I32,  PTR,  PTR,  NONE, NONE, NONE) \
	X(FBX_SYS_CLOCK_SETTIME, I32,  PTR,  NONE, NONE, NONE, NONE) \
	X(FBX_SYS_CLOCK_GETTIME, I32,  PTR,  NONE, NONE, NONE, NONE) \
	X(FBX_SYS_CLOCK_GETRES,  I32,  PTR,  NONE, NONE, NONE, NONE) \
	X(FBX_SYS_CLOCK_NANOSLEEP, I32, I32, PTR,  PTR,  NONE, NONE) \
	X(SYS_syslog,            I32,  PTR,  I32,  NONE, NONE, NONE) \
	X(SYS_ptrace,            LONG, LONG, PTR,  PTR,  NONE, NONE) \
	X(SYS_sched_setparam,    I32,  PTR,  NONE, NONE, NONE, NONE) \
	X(SYS_sched_setscheduler, I32, I32,  PTR,  NONE, NONE, NONE) \
	X(SYS_sched_getscheduler, I32, NONE, NONE, NONE, NONE, NONE) \
	X(SYS_sched_getparam,    I32,  PTR,  NONE, NONE, NONE, NONE) \
	X(SYS_sched_setaffinity, I32,  LONG, PTR,  NONE, NONE, NONE) \
	X(SYS_sched_getaffinity, I32,  LONG, PTR,  NONE, NONE, NONE) \
	X(SYS_sched_yield,       NONE, NONE, NONE, NONE, NONE, NONE) \
	X(SYS_sched_get_priority_max, I32, NONE, NONE, NONE, NONE, NONE) \
	X(SYS_sched_get_priority_min, I32, NONE, NONE, NONE, NONE, NONE) \
	X(FBX_SYS_SCHED_RR_GET_INTERVAL, I32, PTR, NONE, NONE, NONE, NONE) \
	X(SYS_kill,              I32,  I32,  NONE, NONE, NONE, NONE) \
	X(SYS_tkill,             I32,  I32,  NONE, NONE, NONE, NONE) \
	X(SYS_tgkill,            I32,  I32,  I32,  NONE, NONE, NONE) \
	X(SYS_sigaltstack,       PTR,  PTR,  NONE, NONE, NONE, NONE) \
	X(SYS_rt_sigsuspend,     PTR,  LONG, NONE, NONE, NONE, NONE) \
	X(SYS_rt_sigaction,      I32,  PTR,  PTR,  LONG, NONE, NONE) \
	X(SYS_rt_sigprocmask,    I32,  PTR,  PTR,  LONG, NONE, NONE) \
	X(SYS_rt_sigpending,     PTR,  LONG, NONE, NONE, NONE, NONE) \
	X(FBX_SYS_RT_SIGTIMEDWAIT, PTR, PTR, PTR,  LONG, NONE, NONE) \
	X(SYS_setpriority,       I32,  I32,  I32,  NONE, NONE, NONE) \
	X(SYS_getpriority,       I32,  I32,  NONE, NONE, NONE, NONE) \
	X(SYS_reboot,            I32,  I32,  I32,  PTR,  NONE, NONE) \
	X(SYS_setregid,          I32,  I32,  NONE, NONE, NONE, NONE) \
	X(SYS_setgid,            I32,  NONE, NONE, NONE, NONE, NONE) \
	X(SYS_setreuid,          I32,  I32,  NONE, NONE, NONE, NONE) \
	X(SYS_setuid,            I32,  NONE, NONE, NONE, NONE, NONE) \
	X(SYS_setresuid,         I32,  I32,  I32,  NONE, NONE, NONE) \
	X(SYS_getresuid,         PTR,  PTR,  PTR,  NONE, NONE, NONE) \
	X(SYS_setresgid,         I32,  I32,  I32,  NONE, NONE, NONE) \
	X(SYS_getresgid,         PTR,  PTR,  PTR,  NONE, NONE, NONE) \
	X(SYS_setfsuid,          I32,  NONE, NONE, NONE, NONE, NONE) \
	X(SYS_setfsgid,          I32,  NONE, NONE, NONE, NONE, NONE) \
	X(SYS_times,             PTR,  NONE, NONE, NONE, NONE, NONE) \
	X(SYS_setpgid,           I32,  I32,  NONE, NONE, NONE, NONE) \
	X(SYS_getpgid,           I32,  NONE, NONE, NONE, NONE, NONE) \
	X(SYS_getsid,            I32,  NONE, NONE, NONE, NONE, NONE) \
	X(SYS_setsid,            NONE, NONE, NONE, NONE, NONE, NONE) \
	X(SYS_getgroups,         I32,  PTR,  NONE, NONE, NONE, NONE) \
	X(SYS_setgroups,         I32,  PTR,  NONE, NONE, NONE, NONE) \
	X(SYS_uname,             PTR,  NONE, NONE, NONE, NONE, NONE) \
	X(SYS_sethostname,       PTR,  I32,  NONE, NONE, NONE, NONE) \
	X(SYS_setdomainname,     PTR,  I32,  NONE, NONE, NONE, NONE) \
	X(SYS_getrusage,         I32,  PTR,  NONE, NONE, NONE, NONE) \
	X(SYS_umask,             I32,  NONE, NONE, NONE, NONE, NONE) \
	X(SYS_prctl,             I32,  LONG, LONG, LONG, LONG, NONE) \
	X(SYS_getcpu,            PTR,  PTR,  PTR,  NONE, NONE, NONE) \
	X(FBX_SYS_CLOCK_ADJTIME, I32,  PTR,  NONE, NONE, NONE, NONE) \
	X(SYS_getpid,            NONE, NONE, NONE, NONE, NONE, NONE) \
	X(SYS_getppid,           NONE, NONE, NONE, NONE, NONE, NONE) \
	X(SYS_getuid,            NONE, NONE, NONE, NONE, NONE, NONE) \
	X(SYS_geteuid,           NONE, NONE, NONE, NONE, NONE, NONE) \
	X(SYS_getgid,            NONE, NONE, NONE, NONE, NONE, NONE) \
	X(SYS_getegid,           NONE, NONE, NONE, NONE, NONE, NONE) \
	X(SYS_sysinfo,           PTR,  NONE, NONE, NONE, NONE, NONE) \
	X(SYS_msgget,            I32,  I32,  NONE, NONE, NONE, NONE) \
	X(SYS_msgrcv,            I32,  PTR,  LONG, LONG, I32,  NONE) \
	X(SYS_msgsnd,            I32,  PTR,  LONG, I32,  NONE, NONE) \
	X(SYS_semget,            I32,  I32,  I32,  NONE, NONE, NONE) \
	X(FBX_SYS_SEMTIMEDOP,    I32,  PTR,  LONG, PTR,  NONE, NONE) \
	X(SYS_semop,             I32,  PTR,  LONG, NONE, NONE, NONE) \
	X(SYS_shmget,            I32,  LONG, I32,  NONE, NONE, NONE) \
	X(SYS_shmat,             I32,  PTR,  I32,  NONE, NONE, NONE) \
	X(SYS_shmdt,             PTR,  NONE, NONE, NONE, NONE, NONE) \
	X(SYS_socket,            I32,  I32,  I32,  NONE, NONE, NONE) \
	X(SYS_socketpair,        I32,  I32,  I32,  PTR,  NONE, NONE) \
	X(SYS_bind,              I32,  PTR,  I32,  NONE, NONE, NONE) \
	X(SYS_listen,            I32,  I32,  NONE, NONE, NONE, NONE) \
	X(SYS_accept,            I32,  PTR,  PTR,  NONE, NONE, NONE) \
	X(SYS_connect,           I32,  PTR,  I32,  NONE, NONE, NONE) \
	X(SYS_getsockname,       I32,  PTR,  PTR,  NONE, NONE, NONE) \
	X(SYS_getpeername,       I32,  PTR,  PTR,  NONE, NONE, NONE) \
	X(SYS_sendto,            I32,  PTR,  LONG, I32,  PTR,  I32)  \
	X(SYS_recvfrom,          I32,  PTR,  LONG, I32,  PTR,  PTR)  \
	X(SYS_setsockopt,        I32,  I32,  I32,  PTR,  I32,  NONE) \
	X(SYS_getsockopt,        I32,  I32,  I32,  PTR,  PTR,  NONE) \
	X(SYS_shutdown,          I32,  I32,  NONE, NONE, NONE, NONE) \
	X(SYS_sendmsg,           I32,  PTR,  I32,  NONE, NONE, NONE) \
	X(SYS_recvmsg,           I32,  PTR,  I32,  NONE, NONE, NONE) \
	X(SYS_brk,               PTR,  NONE, NONE, NONE, NONE, NONE) \
	X(SYS_munmap,            PTR,  LONG, NONE, NONE, NONE, NONE) \
	X(SYS_mremap,            PTR,  LONG, LONG, I32,  NONE, NONE) \
	X(SYS_clone,             LONG, PTR,  PTR,  PTR,  PTR,  NONE) \
	X(SYS_execve,            PTR,  PTR,  PTR,  NONE, NONE, NONE) \
	X(FBX_SYS_MMAP,          PTR,  LONG, I32,  I32,  I32,  LONG) \
	X(SYS_swapon,            PTR,  I32,  NONE, NONE, NONE, NONE) \
	X(SYS_swapoff,           PTR,  NONE, NONE, NONE, NONE, NONE) \
	X(SYS_mprotect,          PTR,  LONG, I32,  NONE, NONE, NONE) \
	X(SYS_msync,             PTR,  LONG, I32,  NONE, NONE, NONE) \
	X(SYS_mlock,             PTR,  LONG, NONE, NONE, NONE, NONE) \
	X(SYS_munlock,           PTR,  LONG, NONE, NONE, NONE, NONE) \
	X(SYS_mlockall,          I32,  NONE, NONE, NONE, NONE, NONE) \
	X(SYS_munlockall,        NONE, NONE, NONE, NONE, NONE, NONE) \
	X(SYS_mincore,           PTR,  LONG, PTR,  NONE, NONE, NONE) \
	X(SYS_madvise,           PTR,  LONG, I32,  NONE, NONE, NONE) \
	X(SYS_accept4,           I32,  PTR,  PTR,  I32,  NONE, NONE) \
	X(FBX_SYS_RECVMMSG,      I32,  PTR,  I32,  I32,  PTR,  NONE) \
	X(SYS_prlimit64,         I32,  I32,  PTR,  PTR,  NONE, NONE) \
	X(SYS_name_to_handle_at, I32,  PTR,  PTR,  PTR,  I32,  NONE) \
	X(SYS_open_by_handle_at, I32,  PTR,  I32,  NONE, NONE, NONE) \
	X(SYS_syncfs,            I32,  NONE, NONE, NONE, NONE, NONE) \
	X(SYS_setns,             I32,  I32,  NONE, NONE, NONE, NONE) \
	X(SYS_sendmmsg,          I32,  PTR,  I32,  I32,  NONE, NONE) \
	X(SYS_process_vm_readv,  I32,  PTR,  LONG, PTR,  LONG, LONG) \
	X(SYS_process_vm_writev, I32,  PTR,  LONG, PTR,  LONG, LONG) \
	X(SYS_renameat2,         I32,  PTR,  I32,  PTR,  I32,  NONE) \
	X(SYS_execveat,          I32,  PTR,  PTR,  PTR,  I32,  NONE) \
	X(SYS_membarrier,        I32,  I32,  I32,  NONE, NONE, NONE) \
	X(SYS_mlock2,            PTR,  LONG, I32,  NONE, NONE, NONE) \
	X(FBX_SYS_CLOSE_RANGE,   I32,  I32,  I32,  NONE, NONE, NONE) \
	X(SYS_faccessat2,        I32,  PTR,  I32,  I32,  NONE, NONE) \
	X(SYS_fchmodat2,         I32,  PTR,  I32,  I32,  NONE, NONE)
#ifdef __LP64__
#define FBX_VA_SYSCALL_WIDTH(X) \
	X(SYS_statfs,            PTR,  PTR,  NONE, NONE, NONE, NONE) \
	X(SYS_fstatfs,           I32,  PTR,  NONE, NONE, NONE, NONE) \
	X(SYS_truncate,          PTR,  LONG, NONE, NONE, NONE, NONE) \
	X(SYS_ftruncate,         I32,  LONG, NONE, NONE, NONE, NONE) \
	X(SYS_fallocate,         I32,  I32,  LONG, LONG, NONE, NONE) \
	X(SYS_lseek,             I32,  LONG, I32,  NONE, NONE, NONE) \
	X(SYS_pread64,           I32,  PTR,  LONG, LONG, NONE, NONE) \
	X(SYS_pwrite64,          I32,  PTR,  LONG, LONG, NONE, NONE) \
	X(SYS_newfstatat,        I32,  PTR,  PTR,  I32,  NONE, NONE) \
	X(SYS_fstat,             I32,  PTR,  NONE, NONE, NONE, NONE) \
	X(SYS_sync_file_range,   I32,  LONG, LONG, I32,  NONE, NONE) \
	X(SYS_nanosleep,         PTR,  PTR,  NONE, NONE, NONE, NONE) \
	X(SYS_getrlimit,         I32,  PTR,  NONE, NONE, NONE, NONE) \
	X(SYS_setrlimit,         I32,  PTR,  NONE, NONE, NONE, NONE) \
	X(SYS_gettimeofday,      PTR,  PTR,  NONE, NONE, NONE, NONE) \
	X(SYS_settimeofday,      PTR,  PTR,  NONE, NONE, NONE, NONE) \
	X(SYS_adjtimex,          PTR,  NONE, NONE, NONE, NONE, NONE) \
	X(SYS_readahead,         I32,  LONG, LONG, NONE, NONE, NONE) \
	X(SYS_fadvise64,         I32,  LONG, LONG, I32,  NONE, NONE) \
	X(SYS_wait4,             I32,  PTR,  I32,  PTR,  NONE, NONE)
#else
#define FBX_VA_SYSCALL_WIDTH(X) \
	X(SYS_statfs64,          PTR,  LONG, PTR,  NONE, NONE, NONE) \
	X(SYS_fstatfs64,         I32,  LONG, PTR,  NONE, NONE, NONE) \
	X(SYS__llseek,           I32,  LONG, LONG, PTR,  I32,  NONE) \
	X(SYS_truncate64,        PTR,  LONG, LONG, NONE, NONE, NONE) \
	X(SYS_ftruncate64,       I32,  LONG, LONG, NONE, NONE, NONE) \
	X(SYS_fallocate,         I32,  I32,  LONG, LONG, LONG, LONG) \
	X(SYS_pread64,           I32,  PTR,  LONG, LONG, LONG, NONE) \
	X(SYS_pwrite64,          I32,  PTR,  LONG, LONG, LONG, NONE) \
	X(SYS_sync_file_range,   I32,  LONG, LONG, LONG, LONG, I32) \
	X(SYS_readahead,         I32,  LONG, LONG, LONG, NONE, NONE) \
	X(SYS_fadvise64_64,      I32,  LONG, LONG, LONG, LONG, I32)
#endif
#define FBX_VA_SYSCALL(X) FBX_VA_SYSCALL_L5F(X) FBX_VA_SYSCALL_COMMON(X) FBX_VA_SYSCALL_WIDTH(X)
/* SYS_futex's row covers only (uaddr, op). The rest depends on
 * op & FUTEX_CMD_MASK (FUTEX_PRIVATE_FLAG and FUTEX_CLOCK_REALTIME masked off).
 *
 * FUTEX_ROW(op, a3, a4, a5, a6), for arguments 3..6 after (uaddr, op):
 *   val          I32  (u32)
 *   timeout      PTR  (const struct timespec *)
 *   val2         WORD (u32 carried in the timeout slot)
 *   uaddr2       PTR  (u32 *)
 *   val3         I32  (u32: bitset, or the WAKE_OP encoding)
 * A slot Linux ignores for an op keeps its documented type (PTR), so a caller
 * that passes NULL there stays in step. FUTEX_FD (2) was removed from Linux in
 * 2.6.26 and fails ENOSYS. An op with no row fails ENOSYS. */
#define FBX_VA_FUTEX(X) \
	X(FUTEX_WAIT,            I32,  PTR,  NONE, NONE) \
	X(FUTEX_WAKE,            I32,  NONE, NONE, NONE) \
	X(FUTEX_REQUEUE,         I32,  WORD, PTR,  NONE) \
	X(FUTEX_CMP_REQUEUE,     I32,  WORD, PTR,  I32)  \
	X(FUTEX_WAKE_OP,         I32,  WORD, PTR,  I32)  \
	X(FUTEX_LOCK_PI,         I32,  PTR,  NONE, NONE) \
	X(FUTEX_UNLOCK_PI,       NONE, NONE, NONE, NONE) \
	X(FUTEX_TRYLOCK_PI,      NONE, NONE, NONE, NONE) \
	X(FUTEX_WAIT_BITSET,     I32,  PTR,  PTR,  I32)  \
	X(FUTEX_WAKE_BITSET,     I32,  PTR,  PTR,  I32)  \
	X(FUTEX_WAIT_REQUEUE_PI, I32,  PTR,  PTR,  NONE) \
	X(FUTEX_CMP_REQUEUE_PI,  I32,  WORD, PTR,  I32)  \
	X(FUTEX_LOCK_PI2,        I32,  PTR,  NONE, NONE)

/*
 * Consumer note (L4b, L5f). Expand a table into a switch, for example:
 *
 *   #define X(cmd, kind, type) case cmd: k = FBX_VA_KIND_##kind; break;
 *   switch (cmd) { FBX_VA_FCNTL(X) default: return __fbx_einval(); }
 *   #undef X
 *
 * Then read with the matching va_arg: NONE nothing, I32 int, LONG and WORD
 * unsigned long, PTR void *, AGG the named type. The kind tokens are bare
 * names so each consumer chooses its own representation; FBX_VA_KIND_* below
 * is one such choice, given for convenience.
 */
#define FBX_VA_KIND_NONE 0
#define FBX_VA_KIND_I32  1
#define FBX_VA_KIND_LONG 2
#define FBX_VA_KIND_PTR  3
#define FBX_VA_KIND_WORD 4
#define FBX_VA_KIND_AGG  5

#endif
