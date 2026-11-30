/*
 * firebox#B16 L5 (#R5H): the Linux-only API suite.
 *
 * One or more rows per function of #R5H's list (S0's 143 declared-but-absent
 * functions, plus backtrace). Each row calls the function the way a program
 * would and prints one line,
 *
 *     <function>[.<case>] <outcome>
 *
 * where <outcome> is `ok` (the call succeeded AND its effect was observed),
 * `ret=<v>` (a deterministic value), `null`, an errno name (`EPERM`, ...), or
 * `present`/`absent` for a function this libc deliberately does not define.
 * The lines are compared against the same source built natively on the
 * pinned Docker references (Alpine abbc135a7d39, Debian 37e6c80085f8); every
 * difference must be a row functions.tsv classifies as an honest failure.
 *
 * A row whose call reports success but whose effect is missing prints
 * `FALSE-SUCCESS(<detail>)`, and one that fails without an errno prints
 * `BAD(<detail>)`; the exit status counts both. That is the suite's own
 * oracle and needs no reference: build with -DFBX_PLANT to plant stubs that
 * return 0 and do nothing, and their rows must turn FALSE-SUCCESS.
 *
 * Usage: lo <scratch-dir> <path-to-this-binary>
 * Build (Linux): cc -o lo lo.c -lpthread -ldl  (glibc: -lutil for openpty/forkpty)
 */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <ftw.h>
#include <limits.h>
#include <link.h>
#include <malloc.h>
#include <netinet/ether.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <pty.h>
#include <resolv.h>
#include <sched.h>
#include <signal.h>
#include <spawn.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/fanotify.h>
#include <sys/file.h>
#include <sys/fsuid.h>
#include <sys/inotify.h>
#include <sys/ioctl.h>
#include <sys/klog.h>
#if __has_include(<sys/membarrier.h>)
#include <sys/membarrier.h>
#endif
#include <sys/mman.h>
#include <sys/mount.h>
#include <sys/msg.h>
#include <sys/personality.h>
#include <sys/prctl.h>
#include <sys/ptrace.h>
#include <sys/quota.h>
#include <sys/reboot.h>
#include <sys/resource.h>
#include <sys/shm.h>
#include <sys/signalfd.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/statfs.h>
#include <sys/swap.h>
#include <sys/time.h>
#include <sys/uio.h>
#include <sys/wait.h>
#include <sys/xattr.h>
#include <threads.h>
#include <time.h>
#include <ulimit.h>
#include <unistd.h>
#include <utmp.h>
#include <utmpx.h>
#if __has_include(<execinfo.h>)
#include <execinfo.h>
#define HAVE_EXECINFO 1
#endif
#ifdef __GLIBC__
#include <sys/syscall.h>
/* glibc (Debian's 2.41) has no wrapper for these: their rows print presence. */
#define GLIBC_LACKS 1
#endif

extern char **environ;

static int failures;
static const char *dir, *self;
static char scratch[PATH_MAX];

static const char *ename(int e)
{
	switch (e) {
#define E(x) case x: return #x;
	E(EPERM) E(ENOENT) E(ESRCH) E(EINTR) E(EIO) E(E2BIG) E(EBADF) E(ECHILD)
	E(EAGAIN) E(ENOMEM) E(EACCES) E(EFAULT) E(EBUSY) E(EEXIST) E(EXDEV)
	E(ENODEV) E(ENOTDIR) E(EISDIR) E(EINVAL) E(ENFILE) E(EMFILE) E(ENOTTY)
	E(EFBIG) E(ENOSPC) E(ESPIPE) E(EROFS) E(EPIPE) E(ERANGE) E(ENAMETOOLONG)
	E(ENOSYS) E(ENOTEMPTY) E(ELOOP) E(ENODATA) E(EOVERFLOW) E(ENOTSOCK)
	E(EOPNOTSUPP) E(ENOTBLK) E(ESTALE) E(ENOTCONN)
#undef E
	case 0: return "0";
	}
	static char b[32];
	snprintf(b, sizeof b, "E#%d", e);
	return b;
}

static void out(const char *row, const char *fmt, ...)
	__attribute__((format(printf, 2, 3)));
static void out(const char *row, const char *fmt, ...)
{
	char b[256];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(b, sizeof b, fmt, ap);
	va_end(ap);
	if (!strncmp(b, "FALSE-SUCCESS", 13) || !strncmp(b, "BAD", 3)) failures++;
	printf("%s %s\n", row, b);
	fflush(stdout);
}

static void false_success(const char *row, const char *fmt, ...)
	__attribute__((format(printf, 2, 3)));
static void false_success(const char *row, const char *fmt, ...)
{
	char b[200];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(b, sizeof b, fmt, ap);
	va_end(ap);
	out(row, "FALSE-SUCCESS(%s)", b);
}

/* The common shape: r < 0 is a failure whose errno is the outcome; r >= 0 is
 * a success the caller then verifies. */
#define FAIL_OR(row, r, ...) do { \
	long r_ = (long)(r); \
	int e_ = errno; \
	if (r_ < 0) { if (!e_) out(row, "BAD(-1 without errno)"); else out(row, "%s", ename(e_)); } \
	else { __VA_ARGS__; } \
} while (0)
#define VERIFY(row, cond, ...) do { if (cond) out(row, "ok"); else false_success(row, __VA_ARGS__); } while (0)

static int presence(const char *name)
{
	return dlsym(RTLD_DEFAULT, name) != 0;
}

static void row_presence(const char *name)
{
	char row[64];
	snprintf(row, sizeof row, "%s.symbol", name);
	out(row, "%s", presence(name) ? "present" : "absent");
}

static const char *path(const char *leaf)
{
	snprintf(scratch, sizeof scratch, "%s/%s", dir, leaf);
	return scratch;
}

static int mkfile(const char *leaf, const char *content)
{
	int fd = open(path(leaf), O_CREAT | O_TRUNC | O_RDWR, 0644);
	if (fd >= 0 && content && write(fd, content, strlen(content)) < 0) return -1;
	return fd;
}

static pid_t spawn_child(const char *mode)
{
	pid_t pid;
	char *argv[] = {(char *)self, "--child", (char *)mode, (char *)dir, (char *)self, 0};
	fflush(stdout);
	int e = posix_spawn(&pid, self, 0, 0, argv, environ);
	if (e) {
		errno = e;
		return -1;
	}
	return pid;
}

/* Run a mode in a child (rows whose effect is irreversible for the process)
 * and wait for it; the child prints its own rows. */
static void in_child(const char *mode)
{
	pid_t p = spawn_child(mode);
	if (p < 0) {
		out(mode, "BAD(posix_spawn: %s)", ename(errno));
		return;
	}
	int st;
	if (waitpid(p, &st, 0) != p) out(mode, "BAD(waitpid: %s)", ename(errno));
	else if (!WIFEXITED(st)) out(mode, "BAD(child status %#x)", st);
	else failures += WEXITSTATUS(st);
}

#ifdef FBX_PLANT
/* Planted controls: stubs that succeed and do nothing. Each one's rows must
 * print FALSE-SUCCESS. */
int setxattr(const char *p, const char *n, const void *v, size_t s, int f) { return 0; }
int fallocate(int fd, int mode, off_t a, off_t l) { return 0; }
int pthread_setname_np(pthread_t t, const char *n) { return 0; }
ssize_t splice(int a, off_t *b, int c, off_t *d, size_t len, unsigned f) { return len; }
int setpriority(int w, id_t who, int p) { return 0; }
int sethostname(const char *n, size_t l) { return 0; }
ssize_t process_vm_readv(pid_t p, const struct iovec *l, unsigned long ln, const struct iovec *r, unsigned long rn, unsigned long f) { return 3; }
int recvmmsg(int fd, struct mmsghdr *v, unsigned n, unsigned f, struct timespec *t) { return 2; }
int ppoll(struct pollfd *f, nfds_t n, const struct timespec *t, const sigset_t *m) { return 0; }
#endif

/* ---- absent by design, or another slice's ---------------------------- */

static void rows_presence(void)
{
	/* musl defines these only on arches with the syscall (mips, x86, riscv);
	 * wasm has none, as Alpine on aarch64 has none. */
	row_presence("_flush_cache");
	row_presence("cachectl");
	row_presence("cacheflush");
	row_presence("ioperm");
	row_presence("iopl");
	/* musl declares the ucontext functions and defines none. */
	row_presence("getcontext");
	row_presence("makecontext");
	row_presence("setcontext");
	row_presence("swapcontext");
	/* class 4: needs a host module list. */
	/* L5f's slice (syscall() and the functions its numbers reach). */
	row_presence("syscall");
	row_presence("gettid");
	row_presence("getauxval");
	row_presence("statx");
	row_presence("copy_file_range");
}

/* ---- pure userspace -------------------------------------------------- */

static int cmp_r(const void *a, const void *b, void *ctx)
{
	int d = *(const int *)a - *(const int *)b;
	return *(int *)ctx ? -d : d;
}

static int ftw_count;
static int ftw_cb(const char *p, const struct stat *st, int flag)
{
	ftw_count++;
	return 0;
}

static void rows_userspace(void)
{
	struct ether_addr ea, *pe = ether_aton("01:23:45:67:89:ab");
	out("ether_aton", "%s", pe && pe->ether_addr_octet[5] == 0xab ? "ok" : "null");
	pe = ether_aton_r("0a:0b:0c:0d:0e:0f", &ea);
	out("ether_aton_r", "%s", pe == &ea && ea.ether_addr_octet[0] == 10 ? "ok" : "null");
	char nb[32];
	out("ether_ntoa", "%s", ether_ntoa(&ea));
	out("ether_ntoa_r", "%s", ether_ntoa_r(&ea, nb));
	char host[256];
	errno = 0;
	out("ether_line", "ret=%d", ether_line("01:02:03:04:05:06 h", &ea, host));
	out("ether_ntohost", "ret=%d", ether_ntohost(host, &ea));
	out("ether_hostton", "ret=%d", ether_hostton("nosuchhost-l5", &ea));

	struct in_addr a = {htonl(0x0a010203)};
	out("inet_lnaof", "ret=%#x", inet_lnaof(a));
	out("inet_netof", "ret=%#x", inet_netof(a));
	out("inet_makeaddr", "ret=%#x", ntohl(inet_makeaddr(10, 0x010203).s_addr));
	out("inet_network", "ret=%#x", inet_network("10.1.2"));

	int v[] = {3, 1, 2}, desc = 1;
	qsort_r(v, 3, sizeof v[0], cmp_r, &desc);
	out("qsort_r", "%s", v[0] == 3 && v[1] == 2 && v[2] == 1 ? "ok" : "FALSE-SUCCESS(order)");

	mkdir(path("ftw"), 0755);
	mkdir(path("ftw/d"), 0755);
	close(mkfile("ftw/a", 0));
	close(mkfile("ftw/d/b", 0));
	ftw_count = 0;
	int r = ftw(path("ftw"), ftw_cb, 8);
	FAIL_OR("ftw", r, VERIFY("ftw", ftw_count == 4, "visited %d of 4", ftw_count));

	char *cwd = get_current_dir_name(), real[PATH_MAX];
	FAIL_OR("get_current_dir_name", cwd ? 0 : -1,
		VERIFY("get_current_dir_name", getcwd(real, sizeof real) && !strcmp(cwd, real), "%s", cwd));
	free(cwd);

	errno = 0;
	r = getdtablesize();
	out("getdtablesize", "%s", r > 0 ? "ok" : "BAD");

	close(mkfile("acc", "x"));
	errno = 0;
	r = eaccess(path("acc"), R_OK | W_OK);
	FAIL_OR("eaccess", r, out("eaccess", "ok"));
	errno = 0;
	r = euidaccess(path("no-such"), R_OK);
	FAIL_OR("euidaccess.missing", r, out("euidaccess.missing", "FALSE-SUCCESS(missing file accessible)"));

	setusershell();
	char *sh = getusershell();
	out("getusershell", "%s", sh && sh[0] == '/' ? "ok" : "null");
	endusershell();
	out("setusershell", "ok");
	out("endusershell", "ok");

	void *m = memalign(64, 100);
	out("memalign", "%s", m && !((uintptr_t)m % 64) ? "ok" : "null");
	free(m);
	m = valloc(100);
	out("valloc", "%s", m && !((uintptr_t)m % 4096) ? "ok" : "null");
	free(m);

#ifdef GLIBC_LACKS
	row_presence("issetugid");
#else
	out("issetugid", "ret=%d", issetugid());
#endif

	double la[3] = {-1, -1, -1};
	r = getloadavg(la, 3);
	FAIL_OR("getloadavg", r, VERIFY("getloadavg", r == 3 && la[0] >= 0 && la[2] >= 0, "n=%d", r));

	errno = 0;
	long u = ulimit(UL_GETFSIZE);
	struct rlimit fsz;
	getrlimit(RLIMIT_FSIZE, &fsz);
	if (u == -1 && !errno && sizeof(long) < sizeof(rlim_t) && fsz.rlim_cur == RLIM_INFINITY)
		/* musl on every ILP32 arch: RLIM_INFINITY / 512 does not fit a long
		 * and wraps to -1 with errno untouched (glibc returns LONG_MAX). */
		out("ulimit", "ret=-1(ilp32-musl)");
	else
		FAIL_OR("ulimit", u, out("ulimit", "%s", u > 0 ? "ok" : "BAD(0)"));

	errno = 0;
	r = brk(0);
	FAIL_OR("brk", r, out("brk", "ret=%d", r));

	char *t = tempnam(dir, "l5");
	struct stat st;
	FAIL_OR("tempnam", t ? 0 : -1,
		VERIFY("tempnam", !strncmp(t, dir, strlen(dir)) && strstr(t, "/l5") && lstat(t, &st) && errno == ENOENT, "%s", t));
	free(t);
}

/* ---- utmp: musl keeps no utmp database; glibc may --------------------- */

static void rows_utmp(void)
{
	struct utmpx ux = {0};
	struct utmp ut = {0};
	ux.ut_type = USER_PROCESS;
	ut.ut_type = USER_PROCESS;
	strcpy(ux.ut_line, "pts/l5");
	strcpy(ut.ut_line, "pts/l5");
	setutxent();
	out("setutxent", "ok");
	out("getutxent", "%s", getutxent() ? "entry" : "null");
	out("getutxid", "%s", getutxid(&ux) ? "entry" : "null");
	out("getutxline", "%s", getutxline(&ux) ? "entry" : "null");
	errno = 0;
	out("pututxline", "%s", pututxline(&ux) ? "entry" : "null");
	endutxent();
	out("endutxent", "ok");
	setutent();
	out("setutent", "ok");
	out("getutent", "%s", getutent() ? "entry" : "null");
	out("getutid", "%s", getutid(&ut) ? "entry" : "null");
	out("getutline", "%s", getutline(&ut) ? "entry" : "null");
	out("pututline", "%s", pututline(&ut) ? "entry" : "null");
	endutent();
	out("endutent", "ok");
	updwtmpx(path("wtmpx"), &ux);
	out("updwtmpx", "%s", access(path("wtmpx"), F_OK) ? "nofile" : "file");
	updwtmp(path("wtmp"), &ut);
	out("updwtmp", "%s", access(path("wtmp"), F_OK) ? "nofile" : "file");
	errno = 0;
	int r = utmpname(path("utmp"));
	FAIL_OR("utmpname", r, out("utmpname", "ret=%d", r));
	errno = 0;
	r = utmpxname(path("utmpx"));
	FAIL_OR("utmpxname", r, out("utmpxname", "ret=%d", r));
}

/* ---- files ----------------------------------------------------------- */

static void rows_files(void)
{
	struct stat st;
	int fd = mkfile("fa", 0), r;
	errno = 0;
	r = fallocate(fd, 0, 0, 8192);
	FAIL_OR("fallocate", r, fstat(fd, &st);
		VERIFY("fallocate", st.st_size == 8192, "size %lld", (long long)st.st_size));
	errno = 0;
	r = fallocate(fd, FALLOC_FL_KEEP_SIZE, 8192, 4096);
	FAIL_OR("fallocate.keep_size", r, fstat(fd, &st);
		VERIFY("fallocate.keep_size", st.st_size == 8192, "size %lld", (long long)st.st_size));
	errno = 0;
	FAIL_OR("fallocate.badlen", fallocate(fd, 0, 0, 0), out("fallocate.badlen", "FALSE-SUCCESS(len 0)"));
	int p[2];
	pipe(p);
	errno = 0;
	FAIL_OR("fallocate.pipe", fallocate(p[1], 0, 0, 10), out("fallocate.pipe", "FALSE-SUCCESS(pipe)"));
	int ro = open(path("fa"), O_RDONLY);
	errno = 0;
	FAIL_OR("fallocate.rdonly", fallocate(ro, 0, 0, 10), out("fallocate.rdonly", "FALSE-SUCCESS(rdonly)"));

	errno = 0;
	r = readahead(fd, 0, 4096);
	FAIL_OR("readahead", r, out("readahead", "ret=%d", r));
	errno = 0;
	FAIL_OR("readahead.pipe", readahead(p[0], 0, 10), out("readahead.pipe", "ret=0"));

	errno = 0;
	r = sync_file_range(fd, 0, 0, SYNC_FILE_RANGE_WRITE | SYNC_FILE_RANGE_WAIT_AFTER);
	FAIL_OR("sync_file_range", r, out("sync_file_range", "ret=%d", r));
	errno = 0;
	FAIL_OR("sync_file_range.flags", sync_file_range(fd, 0, 0, 0x80), out("sync_file_range.flags", "ret=0"));
	errno = 0;
	FAIL_OR("sync_file_range.pipe", sync_file_range(p[1], 0, 0, SYNC_FILE_RANGE_WRITE), out("sync_file_range.pipe", "ret=0"));

	sync();
	out("sync", "ok");
	errno = 0;
	r = syncfs(fd);
	FAIL_OR("syncfs", r, out("syncfs", "ret=%d", r));
	errno = 0;
	FAIL_OR("syncfs.badfd", syncfs(-1), out("syncfs.badfd", "FALSE-SUCCESS(fd -1)"));

	/* preadv2 / pwritev2 */
	char a[4] = "abcd", b[4] = {0};
	struct iovec wi = {a, 4}, ri = {b, 4};
	errno = 0;
	r = pwritev2(fd, &wi, 1, 100, 0);
	FAIL_OR("pwritev2", r, r = preadv2(fd, &ri, 1, 100, 0);
		VERIFY("pwritev2", r == 4 && !memcmp(a, b, 4), "read back %d", r));
	errno = 0;
	r = pwritev2(fd, &wi, 1, 104, RWF_DSYNC);
	FAIL_OR("pwritev2.dsync", r, memset(b, 0, 4); preadv2(fd, &ri, 1, 104, RWF_HIPRI);
		VERIFY("pwritev2.dsync", !memcmp(a, b, 4), "content"));
	errno = 0;
	r = preadv2(fd, &ri, 1, 100, 0);
	FAIL_OR("preadv2", r, VERIFY("preadv2", r == 4, "n=%d", r));
	lseek(fd, 100, SEEK_SET);
	errno = 0;
	r = preadv2(fd, &ri, 1, -1, 0);
	FAIL_OR("preadv2.curpos", r, VERIFY("preadv2.curpos", r == 4 && lseek(fd, 0, SEEK_CUR) == 104, "pos"));
	errno = 0;
	r = pwritev2(fd, &wi, 1, 0, RWF_NOWAIT);
	FAIL_OR("pwritev2.nowait", r, out("pwritev2.nowait", "ok"));
	errno = 0;
	FAIL_OR("pwritev2.badflag", pwritev2(fd, &wi, 1, 0, 0x40000000), out("pwritev2.badflag", "FALSE-SUCCESS"));

	/* renameat2 */
	close(mkfile("rn-a", "A"));
	close(mkfile("rn-b", "B"));
	char pa[PATH_MAX], pb[PATH_MAX], pc[PATH_MAX];
	snprintf(pa, sizeof pa, "%s/rn-a", dir);
	snprintf(pb, sizeof pb, "%s/rn-b", dir);
	snprintf(pc, sizeof pc, "%s/rn-c", dir);
	errno = 0;
	r = renameat2(AT_FDCWD, pa, AT_FDCWD, pc, 0);
	FAIL_OR("renameat2", r, VERIFY("renameat2", access(pa, F_OK) && !access(pc, F_OK), "not moved"));
	errno = 0;
	r = renameat2(AT_FDCWD, pc, AT_FDCWD, pb, RENAME_NOREPLACE);
	FAIL_OR("renameat2.noreplace_exists", r, out("renameat2.noreplace_exists", "FALSE-SUCCESS(replaced)"));
	errno = 0;
	r = renameat2(AT_FDCWD, pc, AT_FDCWD, pa, RENAME_NOREPLACE);
	FAIL_OR("renameat2.noreplace", r, VERIFY("renameat2.noreplace", !access(pa, F_OK) && access(pc, F_OK), "not moved"));
	errno = 0;
	FAIL_OR("renameat2.badflags", renameat2(AT_FDCWD, pb, AT_FDCWD, pc, 0x100), out("renameat2.badflags", "FALSE-SUCCESS"));

	/* futimes / lutimes */
	struct timeval tv[2] = {{1000, 0}, {2000, 0}};
	errno = 0;
	r = futimes(fd, tv);
	FAIL_OR("futimes", r, fstat(fd, &st); VERIFY("futimes", st.st_mtime == 2000, "mtime %lld", (long long)st.st_mtime));
	char lk[PATH_MAX];
	snprintf(lk, sizeof lk, "%s/lnk", dir);
	unlink(lk);
	symlink("fa", lk);
	tv[1].tv_sec = 3000;
	errno = 0;
	r = lutimes(lk, tv);
	FAIL_OR("lutimes", r, lstat(lk, &st); VERIFY("lutimes", st.st_mtime == 3000, "mtime %lld", (long long)st.st_mtime));

	/* lockf, with the conflict observed from another process */
	errno = 0;
	r = lockf(fd, F_TLOCK, 0);
	FAIL_OR("lockf", r, out("lockf", "ok"));
	in_child("lockf_conflict");
	errno = 0;
	r = lockf(fd, F_ULOCK, 0);
	FAIL_OR("lockf.unlock", r, out("lockf.unlock", "ok"));

	close(ro);
	close(p[0]);
	close(p[1]);
	close(fd);
}

static void child_lockf_conflict(void)
{
	int fd = open(path("fa"), O_RDWR);
	errno = 0;
	int r = lockf(fd, F_TEST, 0);
	FAIL_OR("lockf.conflict", r, out("lockf.conflict", "FALSE-SUCCESS(no conflict seen)"));
}

/* ---- directories ----------------------------------------------------- */

struct ld64 {
	uint64_t ino;
	int64_t off;
	unsigned short reclen;
	unsigned char type;
	char name[];
};

static int names_seen(char *buf, long n, int *count)
{
	int seen = 0;
	for (long i = 0; i < n;) {
		struct ld64 *d = (struct ld64 *)(buf + i);
		if (d->reclen == 0 || d->reclen % 8 || i + d->reclen > n) return -1;
		if (!strcmp(d->name, "e1") && d->type == DT_REG) seen |= 1;
		if (!strcmp(d->name, "e2") && d->type == DT_REG) seen |= 2;
		if (!strcmp(d->name, "sub") && d->type == DT_DIR) seen |= 4;
		if (!d->ino) return -2;
		(*count)++;
		i += d->reclen;
	}
	return seen;
}

static void rows_dirs(void)
{
	mkdir(path("gd"), 0755);
	close(mkfile("gd/e1", 0));
	close(mkfile("gd/e2", 0));
	mkdir(path("gd/sub"), 0755);
	int fd = open(path("gd"), O_RDONLY | O_DIRECTORY);
	char buf[4096];
	int seen = 0, count = 0;
	long n;
	errno = 0;
#ifdef __GLIBC__
	while ((n = syscall(SYS_getdents64, fd, buf, sizeof buf)) > 0) {
#else
	while ((n = getdents(fd, (struct dirent *)buf, sizeof buf)) > 0) {
#endif
		int s = names_seen(buf, n, &count);
		if (s < 0) break;
		seen |= s;
	}
	FAIL_OR("getdents", n, VERIFY("getdents", seen == 7 && count == 5, "seen %#x count %d", seen, count));
#ifdef GLIBC_LACKS
	row_presence("posix_getdents");
#else
	lseek(fd, 0, SEEK_SET);
	/* a 1-record buffer: a small buffer returns one record, then resumes */
	count = seen = 0;
	while ((n = posix_getdents(fd, buf, 40, 0)) > 0) {
		int s = names_seen(buf, n, &count);
		if (s < 0) break;
		seen |= s;
	}
	FAIL_OR("posix_getdents.small", n, VERIFY("posix_getdents.small", seen == 7 && count == 5, "seen %#x count %d", seen, count));
	errno = 0;
	FAIL_OR("posix_getdents.flags", posix_getdents(fd, buf, sizeof buf, 1), out("posix_getdents.flags", "FALSE-SUCCESS"));
	errno = 0;
	FAIL_OR("posix_getdents.tiny", posix_getdents(fd, buf, 8, 0), out("posix_getdents.tiny", "ret>=0"));
	int f = open(path("gd/e1"), O_RDONLY);
	errno = 0;
	FAIL_OR("posix_getdents.notdir", posix_getdents(f, buf, sizeof buf, 0), out("posix_getdents.notdir", "FALSE-SUCCESS"));
	close(f);
#endif
	close(fd);

	DIR *d = opendir(path("gd"));
	struct dirent ent, *res;
	seen = count = 0;
	int e;
	while (!(e = readdir_r(d, &ent, &res)) && res) {
		count++;
		if (!strcmp(res->d_name, "e1")) seen |= 1;
		if (!strcmp(res->d_name, "sub")) seen |= 4;
	}
	if (e) out("readdir_r", "%s", ename(e));
	else VERIFY("readdir_r", seen == 5 && count == 5 && res == 0, "seen %#x count %d", seen, count);
	closedir(d);
}

/* ---- extended attributes --------------------------------------------- */

static void rows_xattr(void)
{
	char f[PATH_MAX], l[PATH_MAX], v[64];
	int fd = mkfile("xa", "x");
	snprintf(f, sizeof f, "%s/xa", dir);
	snprintf(l, sizeof l, "%s/xa-lnk", dir);
	unlink(l);
	symlink("xa", l);
	ssize_t r;
	errno = 0;
	r = listxattr(f, v, sizeof v);
	FAIL_OR("listxattr.fresh", r, out("listxattr.fresh", "ret=%zd", r));
	errno = 0;
	r = setxattr(f, "user.l5", "val", 3, 0);
	FAIL_OR("setxattr", r, r = getxattr(f, "user.l5", v, sizeof v);
		VERIFY("setxattr", r == 3 && !memcmp(v, "val", 3), "getxattr after set: %zd %s", r, ename(errno)));
	errno = 0;
	r = getxattr(f, "user.none", v, sizeof v);
	FAIL_OR("getxattr.unset", r, out("getxattr.unset", "FALSE-SUCCESS(%zd)", r));
	errno = 0;
	r = getxattr(path("no-such"), "user.l5", v, sizeof v);
	FAIL_OR("getxattr.missing", r, out("getxattr.missing", "FALSE-SUCCESS"));
	char longname[300];
	memset(longname, 'a', sizeof longname - 1);
	longname[sizeof longname - 1] = 0;
	memcpy(longname, "user.", 5);
	errno = 0;
	r = getxattr(f, longname, v, sizeof v);
	FAIL_OR("getxattr.longname", r, out("getxattr.longname", "FALSE-SUCCESS"));
	errno = 0;
	r = lgetxattr(l, "user.none", v, sizeof v);
	FAIL_OR("lgetxattr", r, out("lgetxattr", "FALSE-SUCCESS"));
	errno = 0;
	r = fgetxattr(fd, "user.none", v, sizeof v);
	FAIL_OR("fgetxattr", r, out("fgetxattr", "FALSE-SUCCESS"));
	errno = 0;
	r = fgetxattr(-1, "user.none", v, sizeof v);
	FAIL_OR("fgetxattr.badfd", r, out("fgetxattr.badfd", "FALSE-SUCCESS"));
	errno = 0;
	r = llistxattr(l, v, sizeof v);
	FAIL_OR("llistxattr", r, out("llistxattr", "ret>=0"));
	errno = 0;
	r = flistxattr(fd, 0, 0);
	FAIL_OR("flistxattr", r, out("flistxattr", "ret>=0"));
	errno = 0;
	r = listxattr(path("no-such"), v, sizeof v);
	FAIL_OR("listxattr.missing", r, out("listxattr.missing", "FALSE-SUCCESS"));
	errno = 0;
	r = setxattr(f, "user.l5", "v", 1, 0x10);
	FAIL_OR("setxattr.badflags", r, out("setxattr.badflags", "FALSE-SUCCESS"));
	errno = 0;
	r = lsetxattr(l, "user.l5", "v", 1, 0);
	FAIL_OR("lsetxattr", r, out("lsetxattr", "ok"));
	errno = 0;
	r = fsetxattr(fd, "user.l5f", "w", 1, 0);
	FAIL_OR("fsetxattr", r, r = fgetxattr(fd, "user.l5f", v, sizeof v);
		VERIFY("fsetxattr", r == 1 && v[0] == 'w', "fgetxattr after set: %zd", r));
	errno = 0;
	r = removexattr(f, "user.none");
	FAIL_OR("removexattr", r, out("removexattr", "FALSE-SUCCESS"));
	errno = 0;
	r = lremovexattr(l, "user.none");
	FAIL_OR("lremovexattr", r, out("lremovexattr", "FALSE-SUCCESS"));
	errno = 0;
	r = fremovexattr(fd, "user.none");
	FAIL_OR("fremovexattr", r, out("fremovexattr", "FALSE-SUCCESS"));
	close(fd);
}

/* ---- pipes ----------------------------------------------------------- */

static int pipe_has(int fd, const char *want)
{
	char b[64] = {0};
	size_t n = strlen(want);
	int fl = fcntl(fd, F_GETFL);
	fcntl(fd, F_SETFL, fl | O_NONBLOCK);
	ssize_t r = read(fd, b, n);
	fcntl(fd, F_SETFL, fl);
	return r == (ssize_t)n && !memcmp(b, want, n);
}

static void rows_pipes(void)
{
	int p[2], q[2], fd = mkfile("sp", 0);
	pipe(p);
	pipe(q);
	ssize_t r;
	off_t off = 0;
	write(p[1], "hello", 5);
	errno = 0;
	r = splice(p[0], 0, fd, &off, 5, 0);
	char b[16] = {0};
	FAIL_OR("splice.pipe_to_file", r, pread(fd, b, 5, 0);
		VERIFY("splice.pipe_to_file", r == 5 && off == 5 && !memcmp(b, "hello", 5), "r=%zd off=%lld", r, (long long)off));
	off = 1;
	errno = 0;
	r = splice(fd, &off, q[1], 0, 3, 0);
	FAIL_OR("splice.file_to_pipe", r, VERIFY("splice.file_to_pipe", r == 3 && off == 4 && pipe_has(q[0], "ell"), "r=%zd", r));
	errno = 0;
	r = splice(p[0], 0, q[1], 0, 5, SPLICE_F_NONBLOCK);
	FAIL_OR("splice.nonblock_empty", r, out("splice.nonblock_empty", "FALSE-SUCCESS(%zd)", r));
	int g = mkfile("sp2", 0);
	errno = 0;
	r = splice(fd, 0, g, 0, 5, 0);
	FAIL_OR("splice.no_pipe", r, out("splice.no_pipe", "FALSE-SUCCESS"));
	off = 0;
	errno = 0;
	r = splice(p[0], &off, fd, 0, 5, 0);
	FAIL_OR("splice.off_on_pipe", r, out("splice.off_on_pipe", "FALSE-SUCCESS"));

	write(p[1], "teedata", 7);
	errno = 0;
	r = tee(p[0], q[1], 7, 0);
	FAIL_OR("tee", r, VERIFY("tee", r == 7 && pipe_has(q[0], "teedata") && pipe_has(p[0], "teedata"), "r=%zd", r));
	pipe_has(p[0], "teedata");

	struct iovec iov = {"vms", 3};
	errno = 0;
	r = vmsplice(p[1], &iov, 1, 0);
	FAIL_OR("vmsplice", r, VERIFY("vmsplice", r == 3 && pipe_has(p[0], "vms"), "r=%zd", r));
	errno = 0;
	r = vmsplice(fd, &iov, 1, 0);
	FAIL_OR("vmsplice.not_pipe", r, out("vmsplice.not_pipe", "FALSE-SUCCESS"));
	close(fd);
	close(g);
	close(p[0]);
	close(p[1]);
	close(q[0]);
	close(q[1]);
}

/* ---- processes ------------------------------------------------------- */

static void rows_wait(void)
{
	siginfo_t si;
	pid_t c = spawn_child("exit7");
	memset(&si, 0xa5, sizeof si);
	errno = 0;
	int r = c < 0 ? -1 : waitid(P_PID, c, &si, WEXITED);
	FAIL_OR("waitid", r, VERIFY("waitid", si.si_pid == c && si.si_signo == SIGCHLD && si.si_code == CLD_EXITED && si.si_status == 7,
		"pid %d code %d status %d", (int)si.si_pid, si.si_code, si.si_status));

	c = spawn_child("sleep");
	memset(&si, 0xa5, sizeof si);
	errno = 0;
	r = waitid(P_PID, c, &si, WEXITED | WNOHANG);
	FAIL_OR("waitid.wnohang", r, VERIFY("waitid.wnohang", si.si_pid == 0, "si_pid %d", (int)si.si_pid));
	kill(c, SIGKILL);
	memset(&si, 0, sizeof si);
	errno = 0;
	r = waitid(P_PID, c, &si, WEXITED | WNOWAIT);
	FAIL_OR("waitid.wnowait", r, VERIFY("waitid.wnowait", si.si_code == CLD_KILLED && waitpid(c, 0, WNOHANG) == c, "still waitable"));
	waitpid(c, 0, 0); /* reap it whichever way the WNOWAIT row went */
	errno = 0;
	r = waitid(P_PID, c, &si, WEXITED);
	FAIL_OR("waitid.nochild", r, out("waitid.nochild", "FALSE-SUCCESS"));
	errno = 0;
	r = waitid(P_ALL, 0, &si, 0);
	FAIL_OR("waitid.nooptions", r, out("waitid.nooptions", "FALSE-SUCCESS"));
}

static void rows_priority(void)
{
	errno = 0;
	int r = getpriority(PRIO_PROCESS, 0);
	if (errno) out("getpriority", "%s", ename(errno));
	else out("getpriority", "ret=%d", r);
	errno = 0;
	r = getpriority(PRIO_PROCESS, 999999);
	FAIL_OR("getpriority.nosuch", r, out("getpriority.nosuch", "FALSE-SUCCESS"));
	errno = 0;
	r = getpriority(77, 0);
	FAIL_OR("getpriority.badwhich", r, out("getpriority.badwhich", "FALSE-SUCCESS"));
	errno = 0;
	r = setpriority(PRIO_PROCESS, 0, 0);
	FAIL_OR("setpriority.same", r, VERIFY("setpriority.same", getpriority(PRIO_PROCESS, 0) == 0, "nice"));
	errno = 0;
	r = nice(0);
	FAIL_OR("nice.zero", r, out("nice.zero", "ret=%d", r));
	in_child("renice");

	struct rlimit old, cur, nw;
	getrlimit(RLIMIT_NOFILE, &cur);
	errno = 0;
	r = prlimit(0, RLIMIT_NOFILE, 0, &old);
	FAIL_OR("prlimit.get", r, VERIFY("prlimit.get", old.rlim_cur == cur.rlim_cur && old.rlim_max == cur.rlim_max, "differs from getrlimit"));
	nw.rlim_cur = 0;
	nw.rlim_max = RLIM_INFINITY;
	getrlimit(RLIMIT_CORE, &cur);
	if (cur.rlim_max != RLIM_INFINITY) nw.rlim_max = cur.rlim_max;
	errno = 0;
	r = prlimit(getpid(), RLIMIT_CORE, &nw, &old);
	FAIL_OR("prlimit.set", r, getrlimit(RLIMIT_CORE, &cur);
		VERIFY("prlimit.set", cur.rlim_cur == 0, "core cur %llu", (unsigned long long)cur.rlim_cur));
	nw.rlim_cur = 10;
	nw.rlim_max = 5;
	errno = 0;
	r = prlimit(0, RLIMIT_CORE, &nw, 0);
	FAIL_OR("prlimit.inverted", r, out("prlimit.inverted", "FALSE-SUCCESS"));
	errno = 0;
	r = prlimit(999999, RLIMIT_NOFILE, 0, &old);
	FAIL_OR("prlimit.nosuch", r, out("prlimit.nosuch", "FALSE-SUCCESS"));
	in_child("prlimit_parent");

	char hb[256];
	gethostname(hb, sizeof hb);
	errno = 0;
	r = sethostname("l5-host", 7);
	char ha[256];
	FAIL_OR("sethostname", r, gethostname(ha, sizeof ha); VERIFY("sethostname", !strcmp(ha, "l5-host"), "hostname still %s", ha));
	errno = 0;
	r = setdomainname("l5.dom", 6);
	FAIL_OR("setdomainname", r, out("setdomainname", "ok"));

	errno = 0;
	int was = setfsuid(-1), now;
	setfsuid(1234);
	now = setfsuid(-1);
	out("setfsuid", "%s", now == 1234 ? "changed" : now == was ? "unchanged" : "BAD");
	setfsuid(was);
	was = setfsgid(-1);
	setfsgid(1234);
	now = setfsgid(-1);
	out("setfsgid", "%s", now == 1234 ? "changed" : now == was ? "unchanged" : "BAD");
	setfsgid(was);
}

static void child_renice(void)
{
	errno = 0;
	int r = setpriority(PRIO_PROCESS, 0, 5);
	FAIL_OR("setpriority", r, r = getpriority(PRIO_PROCESS, 0);
		VERIFY("setpriority", r == 5, "getpriority %d", r));
	errno = 0;
	r = nice(1);
	FAIL_OR("nice", r, VERIFY("nice", r == 6 || r == 1, "ret %d", r));
}

static void child_prlimit_parent(void)
{
	struct rlimit old;
	errno = 0;
	int r = prlimit(getppid(), RLIMIT_NOFILE, 0, &old);
	FAIL_OR("prlimit.other", r, out("prlimit.other", "%s", old.rlim_cur > 0 ? "ok" : "BAD"));
}

/* ---- prctl and thread names ------------------------------------------ */

static void *named_thread(void *arg)
{
	char n[16] = {0};
	int e = pthread_setname_np(pthread_self(), "l5-thread");
	if (e) out("pthread_setname_np", "%s", ename(e));
	else {
		pthread_getname_np(pthread_self(), n, sizeof n);
		VERIFY("pthread_setname_np", !strcmp(n, "l5-thread"), "name still %s", n);
	}
	return 0;
}

static void rows_prctl(void)
{
	char n[16] = {0}, want[16] = {0};
	const char *base = strrchr(self, '/') ? strrchr(self, '/') + 1 : self;
	strncpy(want, base, 15);
	errno = 0;
	int r = prctl(PR_GET_NAME, n, 0, 0, 0);
	FAIL_OR("prctl.get_name", r, VERIFY("prctl.get_name", !strcmp(n, want), "%s vs %s", n, want));
	int sig = -1;
	errno = 0;
	r = prctl(PR_GET_PDEATHSIG, &sig, 0, 0, 0);
	FAIL_OR("prctl.get_pdeathsig", r, out("prctl.get_pdeathsig", "ret=%d", sig));
	errno = 0;
	r = prctl(PR_SET_PDEATHSIG, 0, 0, 0, 0);
	FAIL_OR("prctl.set_pdeathsig0", r, out("prctl.set_pdeathsig0", "ok"));
	errno = 0;
	r = prctl(9999, 0, 0, 0, 0);
	FAIL_OR("prctl.unknown", r, out("prctl.unknown", "FALSE-SUCCESS"));
	in_child("prctl");

	char tn[16] = {0};
	errno = 0;
	int e = pthread_getname_np(pthread_self(), tn, sizeof tn);
	if (e) out("pthread_getname_np", "%s", ename(e));
	else VERIFY("pthread_getname_np", !strcmp(tn, want), "%s vs %s", tn, want);
	e = pthread_getname_np(pthread_self(), tn, 4);
	out("pthread_getname_np.short", "%s", ename(e));
	pthread_t t;
	pthread_create(&t, 0, named_thread, 0);
	pthread_join(t, 0);
	e = pthread_setname_np(pthread_self(), "0123456789abcdef");
	out("pthread_setname_np.long", "%s", ename(e));

	errno = 0;
	r = personality(0xffffffff);
	FAIL_OR("personality.query", r, out("personality.query", "ret=%#x", r));
	errno = 0;
	r = personality(PER_LINUX);
	FAIL_OR("personality.linux", r, out("personality.linux", "ret=%#x", r));
	in_child("personality");
}

static void child_prctl(void)
{
	char n[16] = {0};
	errno = 0;
	int r = prctl(PR_SET_NAME, "l5-renamed", 0, 0, 0);
	FAIL_OR("prctl.set_name", r, prctl(PR_GET_NAME, n, 0, 0, 0);
		VERIFY("prctl.set_name", !strcmp(n, "l5-renamed"), "name still %s", n));
	int sig = 0;
	errno = 0;
	r = prctl(PR_SET_PDEATHSIG, SIGTERM, 0, 0, 0);
	FAIL_OR("prctl.set_pdeathsig", r, prctl(PR_GET_PDEATHSIG, &sig, 0, 0, 0);
		VERIFY("prctl.set_pdeathsig", sig == SIGTERM, "pdeathsig %d", sig));
	errno = 0;
	r = ptrace(PTRACE_TRACEME, 0, 0, 0);
	FAIL_OR("ptrace.traceme", r, out("ptrace.traceme", "ok"));
}

static void child_personality(void)
{
	errno = 0;
	int r = personality(PER_LINUX | ADDR_NO_RANDOMIZE);
	FAIL_OR("personality.set", r, r = personality(0xffffffff);
		VERIFY("personality.set", r == (PER_LINUX | ADDR_NO_RANDOMIZE), "now %#x", r));
}

/* ---- privileged and absent kernel facilities ------------------------- */

static void rows_privileged(void)
{
	int r;
	errno = 0;
	r = mount("none", path("."), "tmpfs", 0, 0);
	FAIL_OR("mount", r, out("mount", "ok"));
	errno = 0;
	r = mount("none", path("no-such-target"), "tmpfs", 0, 0);
	FAIL_OR("mount.notarget", r, out("mount.notarget", "FALSE-SUCCESS"));
	errno = 0;
	r = umount(path("."));
	FAIL_OR("umount", r, out("umount", "ok"));
	errno = 0;
	r = umount2(path("."), 0x100);
	FAIL_OR("umount2.badflags", r, out("umount2.badflags", "FALSE-SUCCESS"));
	errno = 0;
	r = umount2(path("."), MNT_DETACH);
	FAIL_OR("umount2", r, out("umount2", "ok"));
	errno = 0;
	r = swapon(path("no-swap"), 0);
	FAIL_OR("swapon", r, out("swapon", "ok"));
	errno = 0;
	r = swapoff(path("no-swap"));
	FAIL_OR("swapoff", r, out("swapoff", "ok"));
	errno = 0;
	r = reboot(RB_DISABLE_CAD);
	FAIL_OR("reboot", r, out("reboot", "ok"));
	errno = 0;
	r = acct(0);
	FAIL_OR("acct", r, out("acct", "ok"));
	errno = 0;
	r = vhangup();
	FAIL_OR("vhangup", r, out("vhangup", "ok"));
	errno = 0;
	r = klogctl(10, 0, 0);
	FAIL_OR("klogctl", r, out("klogctl", "ret>=0"));
	char qb[256];
	errno = 0;
	r = quotactl(QCMD(Q_GETQUOTA, USRQUOTA), "/dev/null", 0, qb);
	FAIL_OR("quotactl", r, out("quotactl", "ok"));
	errno = 0;
	r = chroot(path("no-such-root"));
	FAIL_OR("chroot.missing", r, out("chroot.missing", "FALSE-SUCCESS"));
	in_child("chroot");

	union {
		struct file_handle h;
		unsigned char b[sizeof(struct file_handle) + 128];
	} fh;
	fh.h.handle_bytes = 128;
	int mid;
	close(mkfile("fh", 0));
	errno = 0;
	r = name_to_handle_at(AT_FDCWD, path("fh"), &fh.h, &mid, 0);
	FAIL_OR("name_to_handle_at", r, out("name_to_handle_at", "ok"));
	errno = 0;
	r = name_to_handle_at(AT_FDCWD, path("no-such"), &fh.h, &mid, 0);
	FAIL_OR("name_to_handle_at.missing", r, out("name_to_handle_at.missing", "FALSE-SUCCESS"));
	errno = 0;
	r = open_by_handle_at(AT_FDCWD, &fh.h, O_RDONLY);
	FAIL_OR("open_by_handle_at", r, out("open_by_handle_at", "ok"));

#ifdef GLIBC_LACKS
	row_presence("membarrier");
#else
	errno = 0;
	r = membarrier(0 /* MEMBARRIER_CMD_QUERY */, 0);
	FAIL_OR("membarrier", r, out("membarrier", "ret>=0"));
#endif

	struct timeval tv;
	gettimeofday(&tv, 0);
#ifdef GLIBC_LACKS
	/* glibc dereferences a null tv (the kernel and musl return 0). */
	out("settimeofday.null", "skip");
#else
	errno = 0;
	r = settimeofday(0, 0);
	FAIL_OR("settimeofday.null", r, out("settimeofday.null", "ret=%d", r));
#endif
	errno = 0;
	r = settimeofday(&tv, 0);
	FAIL_OR("settimeofday", r, out("settimeofday", "ok"));
#ifdef GLIBC_LACKS
	row_presence("stime");
#else
	time_t now = time(0);
	errno = 0;
	r = stime(&now);
	FAIL_OR("stime", r, out("stime", "ok"));
#endif
	struct timeval old;
	errno = 0;
	r = adjtime(0, &old);
	FAIL_OR("adjtime.read", r, out("adjtime.read", "ok"));
	struct timeval delta = {0, 1000};
	errno = 0;
	r = adjtime(&delta, 0);
	FAIL_OR("adjtime.set", r, out("adjtime.set", "ok"));
}

/* ---- firebox#S7K: functions real crates link -------------------------- */

static int clone_fn(void *a) { return *(int *)a; }
static int phdr_seen;
static int phdr_cb(struct dl_phdr_info *i, size_t size, void *d)
{
	(void)i;
	(void)d;
	if (size < sizeof *i) return -1;
	phdr_seen++;
	return 0;
}
static volatile sig_atomic_t s7k_usr1;
static void s7k_on_usr1(int s) { (void)s; s7k_usr1 = 1; }

static void rows_s7k(void)
{
	long r;
	errno = 0;
	r = unshare(0);
	FAIL_OR("unshare.none", r, out("unshare.none", "ok"));
	errno = 0;
	r = unshare(CLONE_NEWNS);
	FAIL_OR("unshare.newns", r, out("unshare.newns", "ok"));
	errno = 0;
	r = unshare(1);
	FAIL_OR("unshare.badbit", r, out("unshare.badbit", "FALSE-SUCCESS"));
	errno = 0;
	r = setns(-1, 0);
	FAIL_OR("setns.badf", r, out("setns.badf", "FALSE-SUCCESS"));
	int fd = open(dir, O_RDONLY | O_DIRECTORY);
	errno = 0;
	r = setns(fd, 0);
	FAIL_OR("setns.notns", r, out("setns.notns", "FALSE-SUCCESS"));
	close(fd);

	int sv[2];
	socketpair(AF_UNIX, SOCK_DGRAM, 0, sv);
	char a1[] = "aa", a2[] = "bbb";
	struct iovec i1 = { a1, 2 }, i2 = { a2, 3 };
	struct mmsghdr o[2];
	memset(o, 0, sizeof o);
	o[0].msg_hdr.msg_iov = &i1; o[0].msg_hdr.msg_iovlen = 1;
	o[1].msg_hdr.msg_iov = &i2; o[1].msg_hdr.msg_iovlen = 1;
	errno = 0;
	r = sendmmsg(sv[0], o, 2, 0);
	FAIL_OR("sendmmsg", r, VERIFY("sendmmsg", r == 2 && o[0].msg_len == 2 && o[1].msg_len == 3, "r=%ld", r));
	char b1[8] = {0}, b2[8] = {0};
	struct iovec j1 = { b1, 8 }, j2 = { b2, 8 }, j3 = { b2, 8 };
	struct mmsghdr in[3];
	memset(in, 0, sizeof in);
	in[0].msg_hdr.msg_iov = &j1; in[0].msg_hdr.msg_iovlen = 1;
	in[1].msg_hdr.msg_iov = &j2; in[1].msg_hdr.msg_iovlen = 1;
	in[2].msg_hdr.msg_iov = &j3; in[2].msg_hdr.msg_iovlen = 1;
	errno = 0;
	r = recvmmsg(sv[1], in, 3, MSG_WAITFORONE, 0);
	FAIL_OR("recvmmsg.waitforone", r, VERIFY("recvmmsg.waitforone",
		r == 2 && !strcmp(b1, "aa") && !strcmp(b2, "bbb") && in[1].msg_len == 3, "r=%ld", r));
	errno = 0;
	r = recvmmsg(sv[1], in, 1, MSG_DONTWAIT, 0);
	FAIL_OR("recvmmsg.empty", r, out("recvmmsg.empty", "FALSE-SUCCESS"));
	close(sv[0]);
	close(sv[1]);

	static char stk[16384];
	int code = 5;
	errno = 0;
	pid_t p = clone(clone_fn, stk + sizeof stk, SIGCHLD, &code);
	int st = 0;
	FAIL_OR("clone.fork", p, VERIFY("clone.fork",
		waitpid(p, &st, 0) == p && WIFEXITED(st) && WEXITSTATUS(st) == 5, "status %#x", st));
	errno = 0;
	r = clone(clone_fn, stk + sizeof stk, SIGCHLD | CLONE_NEWPID, &code);
	if (r > 0) waitpid((pid_t)r, 0, 0);
	FAIL_OR("clone.newpid", r, out("clone.newpid", "ok"));
	errno = 0;
	r = clone(clone_fn, stk + sizeof stk, CLONE_VM | CLONE_THREAD | CLONE_SIGHAND, &code);
	FAIL_OR("clone.thread", r, out("clone.thread", "ok"));

	errno = 0;
	r = memfd_create("lo", MFD_CLOEXEC);
	FAIL_OR("memfd_create", r, (out("memfd_create", "ok"), close((int)r)));
	void *m = mmap(0, 8192, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	errno = 0;
	r = mlock2(m, 4096, MLOCK_ONFAULT);
	FAIL_OR("mlock2.onfault", r, out("mlock2.onfault", "ok"));
	errno = 0;
	r = mlock2(m, 4096, 4);
	FAIL_OR("mlock2.badflag", r, out("mlock2.badflag", "FALSE-SUCCESS"));
	errno = 0;
	r = remap_file_pages(m, 4096, 0, 0, 0);
	FAIL_OR("remap_file_pages", r, out("remap_file_pages", "ok"));
	munmap(m, 8192);

	int pp[2];
	pipe(pp);
	struct pollfd pf = { pp[0], POLLIN, 0 };
	struct timespec t20 = { 0, 20000000 };
	errno = 0;
	r = ppoll(&pf, 1, &t20, 0);
	FAIL_OR("ppoll.timeout", r, VERIFY("ppoll.timeout", r == 0 && t20.tv_nsec == 20000000, "r=%ld", r));
	/* A pending signal the mask unblocks interrupts the wait (its point). */
	signal(SIGUSR1, s7k_on_usr1);
	sigset_t blk, empty, now;
	sigemptyset(&blk);
	sigaddset(&blk, SIGUSR1);
	sigemptyset(&empty);
	sigprocmask(SIG_BLOCK, &blk, 0);
	raise(SIGUSR1);
	struct timespec t1 = { 1, 0 };
	errno = 0;
	r = ppoll(&pf, 1, &t1, &empty);
	sigprocmask(SIG_BLOCK, 0, &now);
	if (r < 0 && errno == EINTR)
		VERIFY("ppoll.mask", s7k_usr1 && sigismember(&now, SIGUSR1), "handler %d", (int)s7k_usr1);
	else
		FAIL_OR("ppoll.mask", r, false_success("ppoll.mask", "r=%ld", r));
	sigprocmask(SIG_UNBLOCK, &blk, 0);
	signal(SIGUSR1, SIG_DFL);
	close(pp[0]);
	close(pp[1]);

	char dst[8] = {0}, src[] = "xyz";
	struct iovec l = { dst, 3 }, rv = { src, 3 };
	errno = 0;
	r = process_vm_readv(getpid(), &l, 1, &rv, 1, 0);
	FAIL_OR("process_vm_readv.self", r, VERIFY("process_vm_readv.self", r == 3 && !strcmp(dst, "xyz"), "r=%ld", r));
	errno = 0;
	r = process_vm_writev(999999, &l, 1, &rv, 1, 0);
	FAIL_OR("process_vm_writev.missing", r, out("process_vm_writev.missing", "FALSE-SUCCESS"));

	errno = 0;
	r = res_init();
	FAIL_OR("res_init", r, out("res_init", "ok"));
	r = dl_iterate_phdr(phdr_cb, 0);
	VERIFY("dl_iterate_phdr", r == 0 && phdr_seen >= 1, "r=%ld seen=%d", r, phdr_seen);
}

static void child_chroot(void)
{
	errno = 0;
	int r = chroot(dir);
	FAIL_OR("chroot", r, VERIFY("chroot", access("/fa", F_OK) == 0, "root not changed"));
}

static void rows_absent_kernel(void)
{
	int r;
	errno = 0;
	r = inotify_init();
	FAIL_OR("inotify_init", r, close(r); out("inotify_init", "ok"));
	errno = 0;
	int in = inotify_init1(IN_CLOEXEC | IN_NONBLOCK);
	FAIL_OR("inotify_init1", in, mkdir(path("ino"), 0755);
		int wd = inotify_add_watch(in, path("ino"), IN_CREATE);
		close(mkfile("ino/new", 0));
		char eb[512];
		struct pollfd pf = {in, POLLIN};
		poll(&pf, 1, 2000);
		ssize_t n = read(in, eb, sizeof eb);
		VERIFY("inotify_init1", wd >= 0 && n >= (ssize_t)sizeof(struct inotify_event), "no event (wd %d n %zd)", wd, n);
		VERIFY("inotify_add_watch", wd >= 0, "wd");
		VERIFY("inotify_rm_watch", inotify_rm_watch(in, wd) == 0, "rm");
		close(in));
	if (in < 0) {
		errno = 0;
		r = inotify_add_watch(in, dir, IN_CREATE);
		FAIL_OR("inotify_add_watch", r, out("inotify_add_watch", "FALSE-SUCCESS"));
		errno = 0;
		r = inotify_rm_watch(in, 1);
		FAIL_OR("inotify_rm_watch", r, out("inotify_rm_watch", "FALSE-SUCCESS"));
	}

	sigset_t m;
	sigemptyset(&m);
	sigaddset(&m, SIGUSR1);
	sigprocmask(SIG_BLOCK, &m, 0);
	errno = 0;
	int sfd = signalfd(-1, &m, SFD_CLOEXEC | SFD_NONBLOCK);
	FAIL_OR("signalfd", sfd, raise(SIGUSR1);
		struct signalfd_siginfo ssi;
		VERIFY("signalfd", read(sfd, &ssi, sizeof ssi) == sizeof ssi && ssi.ssi_signo == SIGUSR1, "no signal read");
		close(sfd));
	if (sfd < 0) {
		/* drain the blocked SIGUSR1 never raised: nothing pending */
	}

	errno = 0;
	r = fanotify_init(FAN_CLASS_NOTIF, O_RDONLY);
	FAIL_OR("fanotify_init", r, close(r); out("fanotify_init", "ok"));
	errno = 0;
	r = fanotify_mark(-1, FAN_MARK_ADD, FAN_OPEN, AT_FDCWD, dir);
	FAIL_OR("fanotify_mark", r, out("fanotify_mark", "FALSE-SUCCESS"));

	struct statfs sf;
	errno = 0;
	r = statfs(dir, &sf);
	FAIL_OR("statfs", r, VERIFY("statfs", sf.f_bsize > 0 && sf.f_blocks > 0, "bsize"));
	int fd = open(dir, O_RDONLY);
	errno = 0;
	r = fstatfs(fd, &sf);
	FAIL_OR("fstatfs", r, VERIFY("fstatfs", sf.f_bsize > 0, "bsize"));
	close(fd);

	struct {
		long type;
		char text[8];
	} msg = {1, "l5msg"}, got = {0};
	errno = 0;
	int q = msgget(IPC_PRIVATE, IPC_CREAT | 0600);
	FAIL_OR("msgget", q, out("msgget", "ok"));
	errno = 0;
	r = msgsnd(q, &msg, sizeof msg.text, IPC_NOWAIT);
	FAIL_OR("msgsnd", r, out("msgsnd", "ok"));
	errno = 0;
	ssize_t n = msgrcv(q, &got, sizeof got.text, 1, IPC_NOWAIT);
	FAIL_OR("msgrcv", n, VERIFY("msgrcv", n == sizeof msg.text && !strcmp(got.text, "l5msg"), "n=%zd", n));
	errno = 0;
	r = msgctl(q, IPC_RMID, 0);
	FAIL_OR("msgctl", r, out("msgctl", "ok"));

	errno = 0;
	int sh = shmget(IPC_PRIVATE, 4096, IPC_CREAT | 0600);
	FAIL_OR("shmget", sh, out("shmget", "ok"));
	errno = 0;
	char *sp = shmat(sh, 0, 0);
	FAIL_OR("shmat", sp == (void *)-1 ? -1 : 0, strcpy(sp, "l5"); out("shmat", "ok"));
	errno = 0;
	r = shmdt(sp == (void *)-1 ? 0 : sp);
	FAIL_OR("shmdt", r, out("shmdt", "ok"));
	errno = 0;
	r = shmctl(sh, IPC_RMID, 0);
	FAIL_OR("shmctl", r, out("shmctl", "ok"));
}

/* ---- terminals -------------------------------------------------------- */

static void rows_pty(void)
{
	int m, s, r;
	char name[64];
	errno = 0;
	r = openpty(&m, &s, name, 0, 0);
	FAIL_OR("openpty", r, VERIFY("openpty", isatty(s) && !strncmp(name, "/dev/pts/", 9), "%s", name); close(m); close(s));
	errno = 0;
	int pm = posix_openpt(O_RDWR | O_NOCTTY);
	FAIL_OR("posix_openpt", pm, out("posix_openpt", "ok");
		VERIFY("grantpt", grantpt(pm) == 0, "grantpt");
		VERIFY("unlockpt", unlockpt(pm) == 0, "unlockpt");
		char *pn = ptsname(pm);
		VERIFY("ptsname", pn && !strncmp(pn, "/dev/pts/", 9), "%s", pn ? pn : "null");
		char pb[64];
		VERIFY("ptsname_r", ptsname_r(pm, pb, sizeof pb) == 0 && !strncmp(pb, "/dev/pts/", 9), "%s", pb);
		close(pm));
	int fd = mkfile("notty", 0);
	errno = 0;
	r = grantpt(fd);
	FAIL_OR("grantpt.notpty", r, out("grantpt.notpty", "ret=%d", r));
	errno = 0;
	r = unlockpt(fd);
	FAIL_OR("unlockpt.notpty", r, out("unlockpt.notpty", "FALSE-SUCCESS"));
	errno = 0;
	char *pn = ptsname(fd);
	FAIL_OR("ptsname.notpty", pn ? 0 : -1, out("ptsname.notpty", "FALSE-SUCCESS(%s)", pn));
	char pb[64];
	r = ptsname_r(fd, pb, sizeof pb);
	out("ptsname_r.notpty", "%s", ename(r));
	close(fd);

	errno = 0;
	pid_t p = forkpty(&m, name, 0, 0);
	if (p == 0) {
		write(1, "l5pty", 5);
		_exit(0);
	}
	FAIL_OR("forkpty", p, char b[32] = {0}; ssize_t n = 0; int tries = 0;
		while (n < 5 && tries++ < 50) { ssize_t k = read(m, b + n, sizeof b - 1 - n); if (k <= 0) break; n += k; }
		waitpid(p, 0, 0);
		VERIFY("forkpty", strstr(b, "l5pty") != 0, "child output %s", b); close(m));
	in_child("login_tty");

	int sv[2];
	socketpair(AF_UNIX, SOCK_STREAM, 0, sv);
	errno = 0;
	r = sockatmark(sv[0]);
	FAIL_OR("sockatmark.unix", r, out("sockatmark.unix", "ret=%d", r));
	struct sockaddr_in a = {0};
	a.sin_family = AF_INET;
	a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	int l = socket(AF_INET, SOCK_STREAM, 0), c = socket(AF_INET, SOCK_STREAM, 0);
	socklen_t len = sizeof a;
	bind(l, (struct sockaddr *)&a, sizeof a);
	listen(l, 1);
	getsockname(l, (struct sockaddr *)&a, &len);
	connect(c, (struct sockaddr *)&a, sizeof a);
	errno = 0;
	r = sockatmark(c);
	FAIL_OR("sockatmark.tcp", r, out("sockatmark.tcp", "ret=%d", r));
	fd = mkfile("notsock", 0);
	errno = 0;
	r = sockatmark(fd);
	FAIL_OR("sockatmark.file", r, out("sockatmark.file", "FALSE-SUCCESS"));
	close(fd);
	close(l);
	close(c);
	close(sv[0]);
	close(sv[1]);
}

static void child_login_tty(void)
{
	int fd = open(path("notty"), O_RDWR);
	errno = 0;
	int r = login_tty(fd);
	FAIL_OR("login_tty.notty", r, out("login_tty.notty", "FALSE-SUCCESS"));
}

/* firebox#DFZ: libc calls a callback through one fixed type, and programs hand
 * it functions of another type that the native calling convention makes
 * compatible: a void or int result where void * is expected, fewer parameters
 * than are passed, an int result where nothing is read. On Linux each of these
 * calls works; libuv's threadpool depends on the first (uv_thread_create_ex
 * puns `void (*)(void *)` into pthread_create through a union), and musl's own
 * thrd_create passes an `int (*)(void *)`. Each runs in its own child, so one
 * that traps ("indirect call type mismatch", a SIGILL) reports a BAD row
 * instead of ending the suite. */
static volatile int pun_hits;

static void pun_void_start(void *arg) { pun_hits += (int)(intptr_t)arg; }
static void *pun_noarg_start(void) { pun_hits++; return (void *)(intptr_t)5; }
static int pun_int_start(void *arg) { pun_hits++; return (int)(intptr_t)arg; }
static int pun_c11_start(void *arg) { return (int)(intptr_t)arg; }
static int pun_int_dtor(void *v) { pun_hits += (int)(intptr_t)v; return -1; }
static int pun_int_cleanup(void *v) { pun_hits += (int)(intptr_t)v; return -1; }
static int pun_int_once(void) { pun_hits++; return -1; }
static int pun_int_atexit(void)
{
	out("atexit.pun", "ok");
	_exit(0);
}

static pthread_key_t pun_key;
static void *pun_tsd_start(void *arg)
{
	pthread_setspecific(pun_key, arg);
	return 0;
}

static void child_pun(const char *mode)
{
	pthread_t t;
	void *ret = 0;
	int r;
	pun_hits = 0;
	if (!strcmp(mode, "pun_void")) {
		union { void (*in)(void *); void *(*out)(void *); } f;
		f.in = pun_void_start;
		r = pthread_create(&t, 0, f.out, (void *)(intptr_t)3);
		if (r) { out("pthread_create.pun_void", "%s", ename(r)); return; }
		pthread_join(t, &ret);
		VERIFY("pthread_create.pun_void", pun_hits == 3, "hits=%d", pun_hits);
	} else if (!strcmp(mode, "pun_noarg")) {
		r = pthread_create(&t, 0, (void *(*)(void *))(void *)pun_noarg_start, 0);
		if (r) { out("pthread_create.pun_noarg", "%s", ename(r)); return; }
		pthread_join(t, &ret);
		VERIFY("pthread_create.pun_noarg", pun_hits == 1 && ret == (void *)(intptr_t)5,
			"hits=%d ret=%p", pun_hits, ret);
	} else if (!strcmp(mode, "pun_int")) {
		r = pthread_create(&t, 0, (void *(*)(void *))(void *)pun_int_start, (void *)(intptr_t)-7);
		if (r) { out("pthread_create.pun_int", "%s", ename(r)); return; }
		pthread_join(t, &ret);
		/* Linux defines only the low 32 bits of the word an int leaves. */
		VERIFY("pthread_create.pun_int", pun_hits == 1 && (int)(intptr_t)ret == -7,
			"hits=%d ret=%p", pun_hits, ret);
	} else if (!strcmp(mode, "thrd_create")) {
		thrd_t c;
		int res = 0;
		r = thrd_create(&c, pun_c11_start, (void *)(intptr_t)-42);
		if (r != thrd_success) { out("thrd_create.int", "BAD(r=%d)", r); return; }
		thrd_join(c, &res);
		VERIFY("thrd_create.int", res == -42, "res=%d", res);
	} else if (!strcmp(mode, "pun_dtor")) {
		pthread_key_create(&pun_key, (void (*)(void *))(void *)pun_int_dtor);
		r = pthread_create(&t, 0, pun_tsd_start, (void *)(intptr_t)4);
		if (r) { out("pthread_key_create.pun_dtor", "%s", ename(r)); return; }
		pthread_join(t, 0);
		VERIFY("pthread_key_create.pun_dtor", pun_hits == 4, "hits=%d", pun_hits);
	} else if (!strcmp(mode, "pun_cleanup")) {
		pthread_cleanup_push((void (*)(void *))(void *)pun_int_cleanup, (void *)(intptr_t)6);
		pthread_cleanup_pop(1);
		VERIFY("pthread_cleanup_pop.pun", pun_hits == 6, "hits=%d", pun_hits);
	} else if (!strcmp(mode, "pun_once")) {
		static pthread_once_t once = PTHREAD_ONCE_INIT;
		pthread_once(&once, (void (*)(void))(void *)pun_int_once);
		pthread_once(&once, (void (*)(void))(void *)pun_int_once);
		VERIFY("pthread_once.pun", pun_hits == 1, "hits=%d", pun_hits);
	} else if (!strcmp(mode, "pun_atexit")) {
		atexit((void (*)(void))(void *)pun_int_atexit);
		/* The handler exits 0; reaching the end of child_main's return
		 * means it never ran, and the nonzero status counts a failure. */
		failures++;
	}
}

static void rows_fpcast(void)
{
	in_child("pun_void");
	in_child("pun_noarg");
	in_child("pun_int");
	in_child("thrd_create");
	in_child("pun_dtor");
	in_child("pun_cleanup");
	in_child("pun_once");
	in_child("pun_atexit");
}

static void rows_backtrace(void)
{
#ifdef HAVE_EXECINFO
	void *f[16];
	int n = backtrace(f, 16);
	out("backtrace", "%s", n == 0 ? "ret=0" : n > 0 ? "frames" : "BAD");
	char **s = backtrace_symbols(f, n);
	out("backtrace_symbols", "%s", s ? "ok" : "null");
	free(s);
	backtrace_symbols_fd(f, 0, 1);
	out("backtrace_symbols_fd", "ok");
#else
	row_presence("backtrace");
#endif
}

static int child_main(const char *mode)
{
	if (!strcmp(mode, "exit7")) return 7;
	if (!strcmp(mode, "sleep")) {
		sleep(30);
		return 0;
	}
	if (!strcmp(mode, "lockf_conflict")) child_lockf_conflict();
	else if (!strcmp(mode, "renice")) child_renice();
	else if (!strcmp(mode, "prlimit_parent")) child_prlimit_parent();
	else if (!strcmp(mode, "prctl")) child_prctl();
	else if (!strcmp(mode, "personality")) child_personality();
	else if (!strcmp(mode, "chroot")) child_chroot();
	else if (!strcmp(mode, "login_tty")) child_login_tty();
	else if (!strncmp(mode, "pun_", 4) || !strcmp(mode, "thrd_create")) child_pun(mode);
	return failures;
}

int main(int argc, char **argv)
{
	if (argc > 4 && !strcmp(argv[1], "--child")) {
		dir = argv[3];
		self = argv[4];
		return child_main(argv[2]);
	}
	dir = argc > 1 ? argv[1] : "/tmp";
	self = argc > 2 ? argv[2] : argv[0];
	rows_presence();
	rows_userspace();
	rows_utmp();
	rows_files();
	rows_dirs();
	rows_xattr();
	rows_pipes();
	rows_wait();
	rows_priority();
	rows_prctl();
	rows_privileged();
	rows_absent_kernel();
	rows_pty();
	rows_s7k();
	rows_backtrace();
	rows_fpcast();
	printf("# %d failed\n", failures);
	return failures;
}
