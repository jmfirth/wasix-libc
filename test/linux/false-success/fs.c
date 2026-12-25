/*
 * firebox#B16 L4b: the linux family's false-success suite.
 *
 * Each row is a place where a translation between a Linux ABI value and a
 * WASIX wire value can be wrong while the call still "succeeds" (the census in
 * libc-top-half/musl-linux/src/internal/fbx_wire_census.h names the site).
 * Every row asserts what Linux does, so the same source is its own oracle: on
 * the pinned Docker references (Alpine abbc135a7d39, Debian 37e6c80085f8) every
 * row must print `ok`, and under `firebox run` against the linux provider it
 * must print the same lines.
 *
 * Usage: fs <scratch-dir> <dir-holding-the-fs_lib*.so>
 * Output: one `ok <row>` or `not ok <row>: <detail>` line per row (TAP-like);
 * the exit status is the number of failed rows.
 *
 * Build (Linux): cc -o fs fs.c -ldl   (run it by absolute path: vfork re-execs argv[0])
 *   cc -shared -fPIC -o libfs_a.so fs_liba.c   (and fs_libb.c, fs_libc.c)
 */
#define _GNU_SOURCE
#include <sched.h>
#include <arpa/inet.h>
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <pthread.h>
#include <resolv.h>
#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <signal.h>
#include <string.h>
#include <sys/eventfd.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/uio.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <threads.h>
#include <time.h>
#include <unistd.h>

static int failures;
static char detail[256];

/* A row that would block forever where Linux returns (a dropped
 * O_NONBLOCK) is cut off by SIGALRM after 5 s: the blocked call then fails
 * EINTR and the row reports it instead of hanging the suite. */
#define ROW(name, cond)                                                        \
	do {                                                                       \
		detail[0] = 0;                                                         \
		alarm(5);                                                              \
		int row_ok_ = (cond);                                                  \
		alarm(0);                                                              \
		if (row_ok_) printf("ok %s\n", name);                                  \
		else { failures++; printf("not ok %s: %s\n", name, detail); }          \
		fflush(stdout);                                                        \
	} while (0)
/* A row that is red for a filed reason outside libc: it runs and prints, but
 * as a TAP TODO it does not count as a failure (an unexpected pass shows as
 * `ok ... # TODO`). */
#define XROW(name, ticket, cond)                                               \
	do {                                                                       \
		detail[0] = 0;                                                         \
		alarm(5);                                                              \
		int row_ok_ = (cond);                                                  \
		alarm(0);                                                              \
		if (row_ok_) printf("ok %s # TODO %s\n", name, ticket);                \
		else printf("not ok %s # TODO %s: %s\n", name, ticket, detail);        \
		fflush(stdout);                                                        \
	} while (0)
#define WHY(...) snprintf(detail, sizeof detail, __VA_ARGS__)

static int sockopt_int(int fd, int opt)
{
	int v = -12345;
	socklen_t len = sizeof v;
	if (getsockopt(fd, SOL_SOCKET, opt, &v, &len) != 0) return -1000 - errno;
	return v;
}

/* SO_DOMAIN / SO_TYPE: the getsockopt result rows (address_family FROM,
 * sock_type FROM). */
static int row_so_domain(int af, int want)
{
	int fd = socket(af, SOCK_STREAM, 0);
	if (fd < 0) { WHY("socket(%d): %s", af, strerror(errno)); return 0; }
	int got = sockopt_int(fd, SO_DOMAIN);
	close(fd);
	WHY("SO_DOMAIN = %d, want %d", got, want);
	return got == want;
}

static int row_so_type(int type, int want)
{
	int sv[2];
	if (socketpair(AF_UNIX, type, 0, sv) != 0) { WHY("socketpair(%d): %s", type, strerror(errno)); return 0; }
	int got = sockopt_int(sv[0], SO_TYPE);
	close(sv[0]);
	close(sv[1]);
	WHY("SO_TYPE = %d, want %d", got, want);
	return got == want;
}

/* AF_INET 2 must open an IPv4 socket: a 127.0.0.1 bind works and
 * getsockname/accept/getpeername/recvfrom all report family 2. */
static int row_inet_families(void)
{
	int ok = 1;
	struct sockaddr_in a = {0};
	a.sin_family = AF_INET;
	a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	int l = socket(AF_INET, SOCK_STREAM, 0);
	if (l < 0 || bind(l, (struct sockaddr *)&a, sizeof a) != 0 || listen(l, 1) != 0) {
		WHY("listen on 127.0.0.1: %s", strerror(errno));
		return 0;
	}
	struct sockaddr_storage ss;
	socklen_t len = sizeof ss;
	getsockname(l, (struct sockaddr *)&ss, &len);
	struct sockaddr_in bound = *(struct sockaddr_in *)&ss;
	int c = socket(AF_INET, SOCK_STREAM, 0);
	if (connect(c, (struct sockaddr *)&bound, sizeof bound) != 0) { WHY("connect: %s", strerror(errno)); return 0; }
	len = sizeof ss;
	memset(&ss, 0xAA, sizeof ss);
	int s = accept(l, (struct sockaddr *)&ss, &len);
	int acc_family = ss.ss_family;
	len = sizeof ss;
	getpeername(c, (struct sockaddr *)&ss, &len);
	int peer_family = ss.ss_family;
	int sock_family = bound.sin_family;
	ok = s >= 0 && acc_family == 2 && peer_family == 2 && sock_family == 2;
	WHY("getsockname %d accept %d getpeername %d, want 2", sock_family, acc_family, peer_family);
	close(s); close(c); close(l);

	int u1 = socket(AF_INET, SOCK_DGRAM, 0), u2 = socket(AF_INET, SOCK_DGRAM, 0);
	bind(u1, (struct sockaddr *)&a, sizeof a);
	len = sizeof ss;
	getsockname(u1, (struct sockaddr *)&ss, &len);
	sendto(u2, "x", 1, 0, (struct sockaddr *)&ss, len);
	char b;
	len = sizeof ss;
	memset(&ss, 0xAA, sizeof ss);
	ssize_t n = recvfrom(u1, &b, 1, 0, (struct sockaddr *)&ss, &len);
	if (!(n == 1 && ss.ss_family == 2)) {
		ok = 0;
		WHY("recvfrom %zd family %d, want 1 byte from family 2", n, ss.ss_family);
	}
	close(u1); close(u2);
	return ok;
}

/* A lookup for one family answers with that family only, and says "no data"
 * rather than "no such name" when the name has other addresses. */
static int row_lookup_family(int af, const char *want, const char *other)
{
	struct addrinfo hints = {0}, *res = NULL;
	char text[INET6_ADDRSTRLEN];
	hints.ai_family = af;
	hints.ai_socktype = SOCK_STREAM;
	int r = getaddrinfo("localhost", NULL, &hints, &res);
	if (r) { WHY("getaddrinfo: %s", gai_strerror(r)); return 0; }
	for (struct addrinfo *p = res; p; p = p->ai_next)
		if (p->ai_family != af) { WHY("ai_family %d for %d", p->ai_family, af); return 0; }
	freeaddrinfo(res);
	hints.ai_flags = AI_NUMERICHOST;
	if ((r = getaddrinfo(other, NULL, &hints, &res)) != EAI_NODATA) {
		WHY("getaddrinfo(%s) = %d, want EAI_NODATA", other, r);
		return 0;
	}
	struct hostent *h = gethostbyname2("localhost", af);
	if (!h || h->h_addrtype != af || !h->h_addr_list[0]) { WHY("gethostbyname2: no address"); return 0; }
	inet_ntop(af, h->h_addr_list[0], text, sizeof text);
	if (strcmp(text, want)) { WHY("gethostbyname2: %s, want %s", text, want); return 0; }
	if (gethostbyname2(other, af) || h_errno != NO_DATA) { WHY("gethostbyname2(%s): h_errno %d", other, h_errno); return 0; }
	return 1;
}

/* gethostbyname2 refuses any other family. This is Firebox's answer, not
 * Linux's, so the row is built for wasm only: Alpine succeeds, with h_length 4
 * and IPv6 addresses cut to 4 bytes, and Debian's glibc aborts. */
#ifdef __wasm__
static int row_lookup_family_other(void)
{
	static const int families[] = { AF_UNSPEC, AF_UNIX, 99, -1 };
	for (size_t i = 0; i < sizeof families / sizeof *families; i++) {
		struct hostent he, *h = &he;
		char buf[1024];
		int herr = 0;
		int r = gethostbyname2_r("localhost", families[i], &he, buf, sizeof buf, &h, &herr);
		if (r != ENOTSUP || h || herr != NO_RECOVERY) {
			WHY("family %d: %d, h_errno %d, want ENOTSUP and NO_RECOVERY", families[i], r, herr);
			return 0;
		}
		if (gethostbyname2("localhost", families[i]) || h_errno != NO_RECOVERY) {
			WHY("family %d: gethostbyname2: h_errno %d", families[i], h_errno);
			return 0;
		}
	}
	return 1;
}
#endif

/* getaddrinfo ai_family / ai_socktype (address_family FROM on the resolver
 * path, sock_type by name). */
static int row_getaddrinfo(const char *host, int want_family)
{
	struct addrinfo hints = {0}, *res = NULL;
	hints.ai_socktype = SOCK_STREAM;
	int r = getaddrinfo(host, "80", &hints, &res);
	if (r != 0) { WHY("getaddrinfo(%s): %s", host, gai_strerror(r)); return 0; }
	int ok = 1, n = 0, seen = 0;
	for (struct addrinfo *p = res; p; p = p->ai_next, n++) {
		if (p->ai_family == want_family) seen = 1;
		if ((p->ai_family != AF_INET && p->ai_family != AF_INET6) ||
		    p->ai_family != p->ai_addr->sa_family || p->ai_socktype != SOCK_STREAM) {
			ok = 0;
			WHY("entry %d: ai_family %d sa_family %d ai_socktype %d", n, p->ai_family,
			    p->ai_addr->sa_family, p->ai_socktype);
		}
	}
	freeaddrinfo(res);
	if (ok && !seen) { ok = 0; WHY("no ai_family %d among %d results", want_family, n); }
	return ok;
}

/* getifaddrs sa_family: lo carries 127.0.0.1 as family 2. */
static int row_getifaddrs(void)
{
	struct ifaddrs *ifa;
	if (getifaddrs(&ifa) != 0) { WHY("getifaddrs: %s", strerror(errno)); return 0; }
	int ok = 1, lo4 = 0;
	for (struct ifaddrs *p = ifa; p; p = p->ifa_next) {
		if (!p->ifa_addr) continue;
		int f = p->ifa_addr->sa_family;
		if (f != AF_INET && f != AF_INET6 && f != AF_PACKET) { ok = 0; WHY("%s: sa_family %d", p->ifa_name, f); }
		if (f == 2 && ((struct sockaddr_in *)p->ifa_addr)->sin_addr.s_addr == htonl(INADDR_LOOPBACK)) lo4 = 1;
	}
	freeifaddrs(ifa);
	if (ok && !lo4) { ok = 0; WHY("no family-2 entry holding 127.0.0.1"); }
	return ok;
}

/* utimensat UTIME_NOW / UTIME_OMIT (fstflags by name). */
static int row_utime_now(const char *dir)
{
	char p[512];
	snprintf(p, sizeof p, "%s/utime", dir);
	int fd = open(p, O_CREAT | O_WRONLY | O_TRUNC, 0644);
	close(fd);
	struct timespec t[2] = {{100, 0}, {200, 0}};
	if (utimensat(AT_FDCWD, p, t, 0) != 0) { WHY("utimensat set: %s", strerror(errno)); return 0; }
	struct timespec u[2] = {{0, UTIME_OMIT}, {0, UTIME_NOW}};
	time_t before = time(NULL);
	if (utimensat(AT_FDCWD, p, u, 0) != 0) { WHY("utimensat now: %s", strerror(errno)); return 0; }
	struct stat st;
	stat(p, &st);
	WHY("atime %lld (want 100) mtime %lld (want >= %lld)", (long long)st.st_atime,
	    (long long)st.st_mtime, (long long)before - 2);
	return st.st_atime == 100 && st.st_mtime >= before - 2;
}

/* dlopen RTLD_GLOBAL and RTLD_NOLOAD (dl_flags TO). */
static int row_dlopen_global(const char *libdir)
{
	char a[512], b[512];
	snprintf(a, sizeof a, "%s/libfs_a.so", libdir);
	snprintf(b, sizeof b, "%s/libfs_b.so", libdir);
	void *ha = dlopen(a, RTLD_NOW | RTLD_GLOBAL);
	if (!ha) { WHY("dlopen(a, NOW|GLOBAL): %s", dlerror()); return 0; }
	void *hb = dlopen(b, RTLD_NOW);
	if (!hb) { WHY("dlopen(b) needing a's global symbol: %s", dlerror()); return 0; }
	int (*f)(void) = (int (*)(void))dlsym(hb, "fs_b_calls_a");
	int v = f ? f() : -1;
	WHY("fs_b_calls_a() = %d, want 4242", v);
	return v == 4242;
}

static int row_dlopen_noload(const char *libdir)
{
	char c[512], a[512];
	snprintf(c, sizeof c, "%s/libfs_c.so", libdir);
	snprintf(a, sizeof a, "%s/libfs_a.so", libdir);
	void *hc = dlopen(c, RTLD_NOW | RTLD_NOLOAD);
	void *ha = dlopen(a, RTLD_NOW | RTLD_NOLOAD); /* loaded by the GLOBAL row */
	void *ha2 = dlopen(a, RTLD_NOW);
	WHY("NOLOAD of unloaded lib = %p (want NULL); NOLOAD of loaded lib = %p (want %p)", hc, ha, ha2);
	return hc == NULL && ha != NULL && ha == ha2;
}

/* linkat(AT_SYMLINK_FOLLOW) links the target (lookupflags by name). */
static int row_linkat_follow(const char *dir)
{
	char t[512], s[512], h[512];
	snprintf(t, sizeof t, "%s/lk_target", dir);
	snprintf(s, sizeof s, "%s/lk_sym", dir);
	snprintf(h, sizeof h, "%s/lk_hard", dir);
	unlink(t); unlink(s); unlink(h);
	close(open(t, O_CREAT | O_WRONLY, 0644));
	if (symlink("lk_target", s) != 0) { WHY("symlink: %s", strerror(errno)); return 0; }
	if (linkat(AT_FDCWD, s, AT_FDCWD, h, AT_SYMLINK_FOLLOW) != 0) { WHY("linkat: %s", strerror(errno)); return 0; }
	struct stat sh, stt;
	lstat(h, &sh);
	stat(t, &stt);
	WHY("lstat(hard) mode %o ino %llu, target ino %llu", (unsigned)sh.st_mode,
	    (unsigned long long)sh.st_ino, (unsigned long long)stt.st_ino);
	return S_ISREG(sh.st_mode) && sh.st_ino == stt.st_ino;
}

/* lseek SEEK_DATA / SEEK_HOLE on a 100-byte file with no holes (whence). */
static int row_seek_data_hole(const char *dir)
{
	char p[512], buf[100];
	snprintf(p, sizeof p, "%s/seek", dir);
	int fd = open(p, O_CREAT | O_RDWR | O_TRUNC, 0644);
	memset(buf, 'x', sizeof buf);
	write(fd, buf, sizeof buf);
	off_t d0 = lseek(fd, 0, SEEK_DATA);
	off_t d10 = lseek(fd, 10, SEEK_DATA);
	off_t h0 = lseek(fd, 0, SEEK_HOLE);
	off_t pos = lseek(fd, 0, SEEK_CUR);
	errno = 0;
	off_t dend = lseek(fd, 100, SEEK_DATA);
	int e1 = errno;
	errno = 0;
	off_t hend = lseek(fd, 100, SEEK_HOLE);
	int e2 = errno;
	close(fd);
	WHY("DATA@0 %lld DATA@10 %lld HOLE@0 %lld pos %lld DATA@100 %lld/%d HOLE@100 %lld/%d",
	    (long long)d0, (long long)d10, (long long)h0, (long long)pos, (long long)dend, e1,
	    (long long)hend, e2);
	return d0 == 0 && d10 == 10 && h0 == 100 && pos == 100 && dend == -1 && e1 == ENXIO &&
	       hend == -1 && e2 == ENXIO;
}

/* clock_gettime CLOCK_MONOTONIC and CLOCK_BOOTTIME (clockid). #EP2: guest
 * MONOTONIC excludes host sleep, BOOTTIME includes it, so BOOTTIME >=
 * MONOTONIC, as on Linux. */
static int row_clocks(void)
{
	struct timespec m1, m2, bt, mr, mc, rc;
	if (clock_gettime(CLOCK_MONOTONIC, &m1) || clock_gettime(CLOCK_BOOTTIME, &bt) ||
	    clock_gettime(CLOCK_MONOTONIC, &m2)) {
		WHY("clock_gettime: %s", strerror(errno));
		return 0;
	}
	long long a = m1.tv_sec * 1000000000LL + m1.tv_nsec, b = bt.tv_sec * 1000000000LL + bt.tv_nsec,
	          c = m2.tv_sec * 1000000000LL + m2.tv_nsec;
	int extra = clock_gettime(CLOCK_MONOTONIC_RAW, &mr) == 0 &&
	            clock_gettime(CLOCK_MONOTONIC_COARSE, &mc) == 0 &&
	            clock_gettime(CLOCK_REALTIME_COARSE, &rc) == 0;
	WHY("mono %lld boot %lld mono %lld extra-clocks %d", a, b, c, extra);
	return a <= c && b >= a && extra;
}

/* the TO rows that fail loudly when a value is misnumbered */
static int row_shutdown_wr(void)
{
	int sv[2];
	socketpair(AF_UNIX, SOCK_STREAM, 0, sv);
	write(sv[1], "y", 1);
	if (shutdown(sv[0], SHUT_WR) != 0) { WHY("shutdown: %s", strerror(errno)); return 0; }
	char c;
	ssize_t eof = read(sv[1], &c, 1);  /* peer sees EOF */
	ssize_t got = read(sv[0], &c, 1);  /* our read side still open */
	close(sv[0]); close(sv[1]);
	WHY("peer read %zd (want 0), own read %zd (want 1)", eof, got);
	return eof == 0 && got == 1;
}

static int row_fadvise(const char *dir)
{
	char p[512];
	snprintf(p, sizeof p, "%s/fadv", dir);
	int fd = open(p, O_CREAT | O_RDWR, 0644);
	int r1 = posix_fadvise(fd, 0, 0, POSIX_FADV_SEQUENTIAL);
	int r2 = posix_fadvise(fd, 0, 0, POSIX_FADV_RANDOM);
	int r3 = posix_fadvise(fd, 0, 0, 99);
	close(fd);
	WHY("SEQUENTIAL %d RANDOM %d bogus %d (want 0 0 EINVAL=%d)", r1, r2, r3, EINVAL);
	return r1 == 0 && r2 == 0 && r3 == EINVAL;
}

static int row_eventfd_flags(void)
{
	int fd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
	if (fd < 0) { WHY("eventfd: %s", strerror(errno)); return 0; }
	uint64_t v;
	errno = 0;
	ssize_t n = read(fd, &v, sizeof v);
	int e = errno;
	int fdf = fcntl(fd, F_GETFD);
	close(fd);
	WHY("read %zd errno %d (want -1 EAGAIN); FD_CLOEXEC %d", n, e, fdf & FD_CLOEXEC);
	return n == -1 && e == EAGAIN && (fdf & FD_CLOEXEC);
}

static int row_mknodat_cwd(const char *dir)
{
	char sub[512], cwd[512];
	snprintf(sub, sizeof sub, "%s/mknod", dir);
	mkdir(sub, 0755);
	if (!getcwd(cwd, sizeof cwd) || chdir(sub) != 0) { WHY("chdir: %s", strerror(errno)); return 0; }
	unlink("f");
	int r = mknodat(AT_FDCWD, "f", S_IFIFO | 0644, 0);
	int e = errno;
	struct stat st;
	int s = stat("f", &st);
	chdir(cwd);
	WHY("mknodat %d (%s), stat %d mode %o", r, r ? strerror(e) : "-", s, (unsigned)st.st_mode);
	return r == 0 && s == 0 && S_ISFIFO(st.st_mode);
}

/* vfork returns twice: the child's _exit or exec must bring the parent back
 * to this frame with its locals intact and the child's status reaped. On
 * wasm a vfork whose capture is not in the caller's frame traps instead. */
static int row_vfork(const char *self)
{
	volatile int canary = 0x5eed;
	int code[2] = {-1, -1};
	for (int i = 0; i < 2; i++) {
		pid_t p = vfork();
		if (p == 0) {
			if (i) {
				char *a[] = {(char *)self, "--vfork-child", 0};
				execv(self, a);
			}
			_exit(7);
		}
		if (p < 0) { WHY("vfork: %s", strerror(errno)); return 0; }
		int st = 0;
		if (waitpid(p, &st, 0) != p || !WIFEXITED(st)) { WHY("wait status %#x", st); return 0; }
		code[i] = WEXITSTATUS(st);
	}
	WHY("_exit child %d (want 7), exec child %d (want 9), canary %#x", code[0], code[1], canary);
	return code[0] == 7 && code[1] == 9 && canary == 0x5eed;
}

/* firebox#J13: a vfork child borrows the parent's memory and nothing else.
 * Its cwd, signal dispositions, signal mask and rlimits are its own (no
 * CLONE_FS, no CLONE_SIGHAND), so what it changes before _exit or exec must
 * not be the parent's afterwards, while the program it execs must see the
 * child's cwd and dispositions. Firebox keeps all four in libc memory, which
 * the child shares; this row used to read the child's values back in the
 * parent, at rc 0 (the fail-open #J13 names). */
static void vfork_state_usr1(int sig) { (void)sig; }
static int vfork_state_child(void)
{
	char cwd[512];
	struct sigaction sa;
	int r = 0;
	if (getcwd(cwd, sizeof cwd) && strlen(cwd) >= 4 && !strcmp(cwd + strlen(cwd) - 4, "/vfc")) r |= 1;
	if (sigaction(SIGPIPE, 0, &sa) == 0 && sa.sa_handler == SIG_DFL) r |= 2;
	return r;
}
static int row_vfork_child_state(const char *dir, const char *self)
{
	char sub[512], mark[512], here[512];
	snprintf(sub, sizeof sub, "%s/vfc", dir);
	snprintf(mark, sizeof mark, "%s/vfc_mark", dir);
	mkdir(sub, 0755);
	mkdir(mark, 0755);
	if (!getcwd(here, sizeof here) || chdir(dir) != 0) { WHY("chdir: %s", strerror(errno)); return 0; }
	struct rlimit lim = {1 << 20, RLIM_INFINITY}, got;
	setrlimit(RLIMIT_FSIZE, &lim);
	signal(SIGPIPE, SIG_IGN);
	signal(SIGUSR1, vfork_state_usr1);
	sigset_t usr2, mask;
	sigemptyset(&usr2);
	sigaddset(&usr2, SIGUSR2);
	sigprocmask(SIG_BLOCK, &usr2, 0);
	int bad = 0, code = -1;
	char seen[160] = "";
	for (int i = 0; i < 2; i++) {
		pid_t p = vfork();
		if (p == 0) {
			struct rlimit c = {4096, 8192};
			if (chdir("vfc") != 0) _exit(100);
			signal(SIGPIPE, SIG_DFL);
			signal(SIGUSR1, SIG_DFL);
			setrlimit(RLIMIT_FSIZE, &c);
			sigprocmask(SIG_UNBLOCK, &usr2, 0);
			if (i) {
				char *a[] = {(char *)self, "--vfork-state-child", 0};
				execv(self, a);
				_exit(101);
			}
			_exit(0);
		}
		if (p < 0) { WHY("vfork: %s", strerror(errno)); bad = 1; break; }
		int st = 0;
		waitpid(p, &st, 0);
		if (i) code = WIFEXITED(st) ? WEXITSTATUS(st) : -1;
		struct stat s;
		struct sigaction pipe_sa, usr1_sa;
		sigaction(SIGPIPE, 0, &pipe_sa);
		sigaction(SIGUSR1, 0, &usr1_sa);
		getrlimit(RLIMIT_FSIZE, &got);
		sigprocmask(SIG_BLOCK, 0, &mask);
		int rel = stat("vfc_mark", &s) == 0;
		int pipe_ign = pipe_sa.sa_handler == SIG_IGN, usr1_h = usr1_sa.sa_handler == vfork_state_usr1;
		int fsize = got.rlim_cur == (1 << 20) && got.rlim_max == RLIM_INFINITY;
		int blocked = sigismember(&mask, SIGUSR2) == 1;
		if (!(rel && pipe_ign && usr1_h && fsize && blocked)) {
			bad = 1;
			snprintf(seen, sizeof seen, "after %s: relative stat %d, SIGPIPE ignored %d, SIGUSR1 handler %d, "
			         "FSIZE kept %d, SIGUSR2 blocked %d", i ? "exec" : "_exit", rel, pipe_ign, usr1_h, fsize, blocked);
		}
	}
	sigprocmask(SIG_UNBLOCK, &usr2, 0);
	signal(SIGPIPE, SIG_DFL);
	signal(SIGUSR1, SIG_DFL);
	lim.rlim_cur = RLIM_INFINITY;
	setrlimit(RLIMIT_FSIZE, &lim);
	chdir(here);
	WHY("parent %s; exec'd child saw cwd .../vfc %d, SIGPIPE SIG_DFL %d (code %d, want 3)",
	    bad ? seen : "kept all of its state", code >= 0 && (code & 1), code >= 0 && (code & 2) != 0, code);
	return !bad && code == 3;
}

/* ==== firebox#B16 L7: control messages ====================================
 * No import carries ancillary data, so the linux provider answers a control
 * message the way an unsupported optional feature fails, never by dropping
 * it. */

/* The kernel's struct cmsghdr is {size_t cmsg_len; int cmsg_level; int
 * cmsg_type}, and CMSG_ALIGN rounds to a long. The libc layout and macros must
 * agree, or CMSG_DATA lands on the wrong bytes. wasm takes riscv32's numbers
 * (12/16/16) and riscv64's (16/20/24). */
static int row_cmsg_layout(void)
{
	union { struct cmsghdr h; unsigned char b[CMSG_SPACE(sizeof(int)) + CMSG_SPACE(2 * sizeof(int))]; } u;
	memset(&u, 0, sizeof u);
	struct msghdr m = {0};
	m.msg_control = u.b;
	m.msg_controllen = sizeof u.b;
	struct cmsghdr *c1 = CMSG_FIRSTHDR(&m);
	c1->cmsg_len = CMSG_LEN(sizeof(int));
	struct cmsghdr *c2 = CMSG_NXTHDR(&m, c1);
	if (c2) c2->cmsg_len = CMSG_LEN(2 * sizeof(int));
	struct cmsghdr *c3 = c2 ? CMSG_NXTHDR(&m, c2) : (struct cmsghdr *)1;
	size_t hdr = sizeof(struct cmsghdr), len4 = CMSG_LEN(4), sp4 = CMSG_SPACE(4);
	WHY("sizeof %zu (want %zu), level@%zu type@%zu, ALIGN(1) %zu, LEN(4) %zu, SPACE(4) %zu, "
	    "first %d, next at +%td (want +%zu), last %p, DATA at +%td",
	    hdr, sizeof(size_t) + 2 * sizeof(int), offsetof(struct cmsghdr, cmsg_level),
	    offsetof(struct cmsghdr, cmsg_type), (size_t)CMSG_ALIGN(1), len4, sp4, c1 == &u.h,
	    c2 ? (unsigned char *)c2 - u.b : -1, sp4, (void *)c3, CMSG_DATA(c1) - u.b);
	int ok = hdr == sizeof(size_t) + 2 * sizeof(int) && offsetof(struct cmsghdr, cmsg_level) == sizeof(size_t) &&
	         offsetof(struct cmsghdr, cmsg_type) == sizeof(size_t) + sizeof(int) &&
	         CMSG_ALIGN(1) == sizeof(long) && len4 == CMSG_ALIGN(hdr) + 4 &&
	         sp4 == CMSG_ALIGN(hdr) + CMSG_ALIGN(4) && c1 == &u.h && c2 &&
	         (unsigned char *)c2 - u.b == (ptrdiff_t)sp4 && c3 == NULL &&
	         CMSG_DATA(c1) - u.b == (ptrdiff_t)CMSG_ALIGN(hdr);
#ifdef __wasm__
	ok = ok && hdr == (sizeof(long) == 8 ? 16 : 12) && len4 == (sizeof(long) == 8 ? 20 : 16) &&
	     sp4 == (sizeof(long) == 8 ? 24 : 16);
#endif
	return ok;
}

/* A one-byte sendmsg on sv[0] carrying `control` (len bytes). */
static ssize_t send_ctl(int s, void *control, size_t len)
{
	struct iovec iov = {"m", 1};
	struct msghdr m = {0};
	m.msg_iov = &iov;
	m.msg_iovlen = 1;
	m.msg_control = control;
	m.msg_controllen = len;
	return sendmsg(s, &m, 0);
}

/* SCM_RIGHTS over AF_UNIX either passes the descriptor, so the received fd
 * shares the sender's open file description (an lseek through it moves the
 * sender's offset), or, where descriptors cannot cross, fails EOPNOTSUPP with
 * nothing sent: the cascade's answer until an additive import exists. A
 * sendmsg that counts the byte as sent while the peer gets no descriptor is
 * the false success this row is for. */
static int row_scm_rights(const char *dir, int type)
{
	char p[512];
	snprintf(p, sizeof p, "%s/scm_%d", dir, type);
	int f = open(p, O_CREAT | O_RDWR | O_TRUNC, 0644);
	write(f, "0123456789", 10);
	lseek(f, 0, SEEK_SET);
	int sv[2];
	if (f < 0 || socketpair(AF_UNIX, type, 0, sv) != 0) { WHY("setup: %s", strerror(errno)); return 0; }
	union { struct cmsghdr h; unsigned char b[CMSG_SPACE(sizeof(int))]; } u;
	memset(&u, 0, sizeof u);
	u.h.cmsg_len = CMSG_LEN(sizeof(int));
	u.h.cmsg_level = SOL_SOCKET;
	u.h.cmsg_type = SCM_RIGHTS;
	memcpy(CMSG_DATA(&u.h), &f, sizeof f);
	errno = 0;
	ssize_t n = send_ctl(sv[0], u.b, sizeof u.b);
	int e = errno, ok = 0;
	if (n == -1 && e == EOPNOTSUPP) {
		char b;
		errno = 0;
		ssize_t r = recv(sv[1], &b, 1, MSG_DONTWAIT);
		ok = r == -1 && errno == EAGAIN;
		WHY("sendmsg EOPNOTSUPP, then the peer's recv = %zd (%s), want -1 EAGAIN: nothing sent", r, strerror(errno));
	} else if (n == 1) {
		union { struct cmsghdr h; unsigned char b[CMSG_SPACE(sizeof(int)) + 16]; } ru;
		memset(&ru, 0, sizeof ru);
		char b = 0;
		struct iovec riov = {&b, 1};
		struct msghdr rm = {0};
		rm.msg_iov = &riov;
		rm.msg_iovlen = 1;
		rm.msg_control = ru.b;
		rm.msg_controllen = sizeof ru.b;
		ssize_t r = recvmsg(sv[1], &rm, MSG_DONTWAIT);
		struct cmsghdr *rc = r == 1 ? CMSG_FIRSTHDR(&rm) : NULL;
		int got = -1, shared = 0;
		if (rc && rc->cmsg_level == SOL_SOCKET && rc->cmsg_type == SCM_RIGHTS &&
		    rc->cmsg_len == CMSG_LEN(sizeof(int)))
			memcpy(&got, CMSG_DATA(rc), sizeof got);
		struct stat a, c;
		if (got >= 0 && got != f && fstat(got, &a) == 0 && fstat(f, &c) == 0 && a.st_ino == c.st_ino &&
		    a.st_dev == c.st_dev) {
			lseek(got, 7, SEEK_SET);
			shared = lseek(f, 0, SEEK_CUR) == 7;
		}
		ok = shared;
		WHY("sendmsg sent %zd; the peer's recvmsg %zd, msg_controllen %zu, fd %d, shared description %d",
		    n, r, (size_t)rm.msg_controllen, got, shared);
		if (got >= 0) close(got);
	} else {
		WHY("sendmsg = %zd (%s), want 1 (passed) or -1 EOPNOTSUPP (refused)", n, strerror(e));
	}
	close(sv[0]); close(sv[1]); close(f);
	return ok;
}

/* A control buffer too short to hold a header carries no message
 * (CMSG_FIRSTHDR is NULL), so the data goes as if there were none; a header
 * whose cmsg_len is shorter than itself, or overruns the buffer, is EINVAL
 * with nothing sent. */
static int row_cmsg_short_and_bad(void)
{
	int sv[2];
	if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) != 0) { WHY("socketpair: %s", strerror(errno)); return 0; }
	union { struct cmsghdr h; unsigned char b[CMSG_SPACE(sizeof(int))]; } u;
	memset(&u, 0, sizeof u);
	ssize_t s1 = send_ctl(sv[0], u.b, sizeof(struct cmsghdr) - 1);
	char b[4];
	ssize_t r1 = recv(sv[1], b, sizeof b, MSG_DONTWAIT);
	u.h.cmsg_level = SOL_SOCKET;
	u.h.cmsg_type = SCM_RIGHTS;
	u.h.cmsg_len = sizeof(struct cmsghdr) - 1;
	errno = 0;
	ssize_t s2 = send_ctl(sv[0], u.b, sizeof u.b);
	int e2 = errno;
	u.h.cmsg_len = sizeof u.b + 1;
	errno = 0;
	ssize_t s3 = send_ctl(sv[0], u.b, sizeof u.b);
	int e3 = errno;
	errno = 0;
	ssize_t r2 = recv(sv[1], b, sizeof b, MSG_DONTWAIT);
	int e4 = errno;
	close(sv[0]); close(sv[1]);
	WHY("short buffer: sent %zd, peer got %zd (want 1 1); cmsg_len short %zd/%d, long %zd/%d (want -1 EINVAL); "
	    "then peer %zd/%d (want -1 EAGAIN)", s1, r1, s2, e2, s3, e3, r2, e4);
	return s1 == 1 && r1 == 1 && s2 == -1 && e2 == EINVAL && s3 == -1 && e3 == EINVAL && r2 == -1 && e4 == EAGAIN;
}

/* struct msghdr is 28 bytes on wasm32 and 56 on wasm64 (musl's LP64 padding
 * around msg_iovlen and msg_controllen): a gather of three iovecs and a
 * scatter into two must cross intact, with msg_control placed where the
 * layout puts it (#B16 r3 section 3, "wasm64 msghdr 56"). */
static int row_msghdr_iov(void)
{
	int sv[2];
	if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) != 0) { WHY("socketpair: %s", strerror(errno)); return 0; }
	struct iovec out[3] = {{"ab", 2}, {"cde", 3}, {"f", 1}};
	struct msghdr m = {0};
	m.msg_iov = out;
	m.msg_iovlen = 3;
	ssize_t n = sendmsg(sv[0], &m, 0);
	char x[4] = {0}, y[8] = {0};
	struct iovec in[2] = {{x, 4}, {y, 8}};
	unsigned char ctl[32];
	struct msghdr r = {0};
	r.msg_iov = in;
	r.msg_iovlen = 2;
	r.msg_control = ctl;
	r.msg_controllen = sizeof ctl;
	ssize_t k = recvmsg(sv[1], &r, 0);
	close(sv[0]); close(sv[1]);
	size_t want = sizeof(void *) == 8 ? 56 : 28;
	WHY("sizeof(struct msghdr) %zu (want %zu), sent %zd, got %zd '%.4s|%.8s', msg_controllen %zu", sizeof(struct msghdr),
	    want, n, k, x, y, (size_t)r.msg_controllen);
	int ok = n == 6 && k == 6 && !memcmp(x, "abcd", 4) && !memcmp(y, "ef", 2) && r.msg_controllen == 0;
#ifdef __wasm__
	ok = ok && sizeof(struct msghdr) == want;
#endif
	return ok;
}

/* recvmsg reports how much control data it wrote: none here, so
 * msg_controllen is 0 and MSG_CTRUNC clear, whatever the caller left in the
 * buffer. A stale length makes CMSG_FIRSTHDR walk the caller's garbage. Both
 * recvmsg paths: no msg_name (AF_UNIX) and msg_name (UDP). */
static int recv_ctl_check(int s, int named, char *what, size_t wn)
{
	unsigned char ctl[64];
	memset(ctl, 0xAA, sizeof ctl);
	char b = 0;
	struct sockaddr_storage ss;
	struct iovec iov = {&b, 1};
	struct msghdr m = {0};
	m.msg_iov = &iov;
	m.msg_iovlen = 1;
	m.msg_control = ctl;
	m.msg_controllen = sizeof ctl;
	m.msg_flags = -1;
	if (named) { m.msg_name = &ss; m.msg_namelen = sizeof ss; }
	ssize_t r = recvmsg(s, &m, 0);
	snprintf(what, wn, "%s: recvmsg %zd, msg_controllen %zu, msg_flags %#x, FIRSTHDR %p", named ? "udp" : "unix",
	         r, (size_t)m.msg_controllen, (unsigned)m.msg_flags, (void *)CMSG_FIRSTHDR(&m));
	return r == 1 && b == 'z' && m.msg_controllen == 0 && !(m.msg_flags & MSG_CTRUNC) && !CMSG_FIRSTHDR(&m);
}

static int row_recvmsg_controllen(void)
{
	char w1[128], w2[128];
	int sv[2];
	if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) != 0) { WHY("socketpair: %s", strerror(errno)); return 0; }
	send(sv[0], "z", 1, 0);
	int ok1 = recv_ctl_check(sv[1], 0, w1, sizeof w1);
	close(sv[0]); close(sv[1]);
	struct sockaddr_in a = {0};
	a.sin_family = AF_INET;
	a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	int u1 = socket(AF_INET, SOCK_DGRAM, 0), u2 = socket(AF_INET, SOCK_DGRAM, 0);
	socklen_t len = sizeof a;
	bind(u1, (struct sockaddr *)&a, sizeof a);
	getsockname(u1, (struct sockaddr *)&a, &len);
	sendto(u2, "z", 1, 0, (struct sockaddr *)&a, len);
	int ok2 = recv_ctl_check(u1, 1, w2, sizeof w2);
	close(u1); close(u2);
	WHY("%s; %s (want 1, 0, no MSG_CTRUNC, NULL)", w1, w2);
	return ok1 && ok2;
}

/* ==== firebox#B16 L7: O_PATH ==============================================
 * An O_PATH descriptor names an object without opening it (open(2)): no
 * access mode, no permission check on the object, no FIFO or device open, a
 * symlink itself under O_NOFOLLOW. It works for fstat, fchdir, dup, F_GETFD/
 * F_SETFD/F_GETFL, close, and as a dirfd; every operation on the object's data
 * or metadata fails EBADF. An ordinary open with its rights stripped is the
 * false success these rows catch. */

/* The operations Linux refuses on an O_PATH fd, each expected to fail EBADF;
 * returns a bitmask of the ones that did something else. */
static unsigned opath_refusals(int fd, int is_dir, char *out, size_t on)
{
	static const char *names[] = {"read", "write", "fchmod", "fchown", "fsync", "lseek", "ftruncate",
	                              "futimens", "F_SETFL", "ioctl", "fadvise"};
	int bad[11];
	char b;
	errno = 0; bad[0] = !(read(fd, &b, 1) == -1 && errno == EBADF);
	errno = 0; bad[1] = !(write(fd, "x", 1) == -1 && errno == EBADF);
	/* fchmod and fchown are the two musl reroutes through /proc/self/fd/N
	 * (src/stat/fchmod.c, src/unistd/fchown.c), so on musl they succeed and
	 * act where the kernel and glibc say EBADF. Either is Linux; success
	 * without the effect is not. */
	struct stat s0, s1;
	fstat(fd, &s0);
	errno = 0;
	int rm = fchmod(fd, (s0.st_mode & 07777) ^ 0100);
	fstat(fd, &s1);
	bad[2] = rm == -1 ? errno != EBADF : (rm != 0 || s1.st_mode == s0.st_mode);
	if (rm == 0) fchmod(fd, s0.st_mode & 07777);
	errno = 0;
	int ro = fchown(fd, s0.st_uid, s0.st_gid);
	bad[3] = !(ro == 0 || (ro == -1 && errno == EBADF));
	errno = 0; bad[4] = !(fsync(fd) == -1 && errno == EBADF);
	errno = 0; bad[5] = !(lseek(fd, 0, SEEK_SET) == -1 && errno == EBADF);
	errno = 0; bad[6] = is_dir ? 0 : !(ftruncate(fd, 0) == -1 && errno == EBADF);
	errno = 0; bad[7] = !(futimens(fd, NULL) == -1 && errno == EBADF);
	errno = 0; bad[8] = !(fcntl(fd, F_SETFL, O_NONBLOCK) == -1 && errno == EBADF);
	int nread;
	errno = 0; bad[9] = !(ioctl(fd, FIONREAD, &nread) == -1 && errno == EBADF);
	bad[10] = posix_fadvise(fd, 0, 0, POSIX_FADV_NORMAL) != EBADF;
	unsigned mask = 0;
	size_t k = 0;
	out[0] = 0;
	for (int i = 0; i < 11; i++)
		if (bad[i]) { mask |= 1u << i; k += snprintf(out + k, k < on ? on - k : 0, " %s", names[i]); }
	return mask;
}

static int row_opath_dir(const char *dir)
{
	char d[512], x[512], cwd[512], ref[160];
	snprintf(d, sizeof d, "%s/opd", dir);
	snprintf(x, sizeof x, "%s/opd/x", dir);
	mkdir(d, 0755);
	close(open(x, O_CREAT | O_WRONLY, 0644));
	int fd = open(d, O_PATH | O_DIRECTORY);
	if (fd < 0) { WHY("open(O_PATH|O_DIRECTORY): %s", strerror(errno)); return 0; }
	struct stat st, st2, sx;
	int fst = fstat(fd, &st) == 0 && S_ISDIR(st.st_mode);
	int empty = fstatat(fd, "", &st2, AT_EMPTY_PATH) == 0 && st2.st_ino == st.st_ino;
	int xf = openat(fd, "x", O_RDONLY);
	int dirfd_ok = xf >= 0 && fstatat(fd, "x", &sx, 0) == 0 && S_ISREG(sx.st_mode);
	close(xf);
	int fchd = getcwd(cwd, sizeof cwd) && fchdir(fd) == 0 && access("x", F_OK) == 0;
	chdir(cwd);
	int fl = fcntl(fd, F_GETFL);
	int getfl = fl != -1 && (fl & O_PATH) == O_PATH;
	int fdf = fcntl(fd, F_SETFD, FD_CLOEXEC) == 0 && fcntl(fd, F_GETFD) == FD_CLOEXEC;
	unsigned refused = opath_refusals(fd, 1, ref, sizeof ref);
	close(fd);
	WHY("fstat %d AT_EMPTY_PATH %d dirfd %d fchdir %d F_GETFL %#x F_SETFD %d; not EBADF:%s", fst, empty,
	    dirfd_ok, fchd, (unsigned)fl, fdf, refused ? ref : " -");
	return fst && empty && dirfd_ok && fchd && getfl && fdf && !refused;
}

/* A regular file: the access mode, O_CREAT and O_TRUNC are ignored (nothing
 * is created or truncated), and the data is unreachable. */
static int row_opath_file(const char *dir)
{
	char f[512], g[512], ref[160];
	snprintf(f, sizeof f, "%s/opf", dir);
	snprintf(g, sizeof g, "%s/opf_missing", dir);
	int w = open(f, O_CREAT | O_WRONLY | O_TRUNC, 0640);
	write(w, "abc", 3);
	close(w);
	unlink(g);
	int fd = open(f, O_PATH | O_RDWR | O_CREAT | O_TRUNC, 0600);
	if (fd < 0) { WHY("open(O_PATH|O_RDWR|O_CREAT|O_TRUNC): %s", strerror(errno)); return 0; }
	struct stat st;
	int fst = fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_size == 3 && (st.st_mode & 0777) == 0640;
	errno = 0;
	int m = open(g, O_PATH | O_CREAT, 0644);
	int me = errno;
	int created = access(g, F_OK) == 0;
	int fl = fcntl(fd, F_GETFL);
	unsigned refused = opath_refusals(fd, 0, ref, sizeof ref);
	errno = 0;
	void *p = mmap(NULL, 3, PROT_READ, MAP_SHARED, fd, 0);
	int mmap_ok = p == MAP_FAILED && errno == EBADF;
	if (p != MAP_FAILED) munmap(p, 3);
	fstat(fd, &st);
	close(fd);
	if (m >= 0) close(m);
	WHY("fstat size %lld mode %o; O_CREAT of a missing name %d/%s created %d; F_GETFL %#x; mmap EBADF %d; "
	    "size after %lld; not EBADF:%s", (long long)st.st_size, (unsigned)(st.st_mode & 0777), m, strerror(me),
	    created, (unsigned)fl, mmap_ok, (long long)st.st_size, refused ? ref : " -");
	return fst && m == -1 && me == ENOENT && !created && fl != -1 && (fl & O_PATH) == O_PATH && mmap_ok &&
	       st.st_size == 3 && !refused;
}

/* O_PATH|O_NOFOLLOW on a symlink is a descriptor for the link itself
 * (fstat says S_IFLNK, readlinkat(fd, "") reads it); without O_NOFOLLOW it
 * names the target. */
static int row_opath_symlink(const char *dir)
{
	char t[512], l[512], buf[64];
	snprintf(t, sizeof t, "%s/opf", dir);
	snprintf(l, sizeof l, "%s/opl", dir);
	unlink(l);
	if (symlink("opf", l) != 0) { WHY("symlink: %s", strerror(errno)); return 0; }
	int fd = open(l, O_PATH | O_NOFOLLOW);
	if (fd < 0) { WHY("open(link, O_PATH|O_NOFOLLOW): %s", strerror(errno)); return 0; }
	struct stat st, sa, sf;
	int lnk = fstat(fd, &st) == 0 && S_ISLNK(st.st_mode);
	int lnk2 = fstatat(fd, "", &sa, AT_EMPTY_PATH | AT_SYMLINK_NOFOLLOW) == 0 && S_ISLNK(sa.st_mode);
	ssize_t n = readlinkat(fd, "", buf, sizeof buf - 1);
	if (n >= 0) buf[n] = 0;
	int ff = open(l, O_PATH);
	int follow = ff >= 0 && fstat(ff, &sf) == 0 && S_ISREG(sf.st_mode);
	close(fd);
	if (ff >= 0) close(ff);
	WHY("fstat S_ISLNK %d, fstatat(\"\") S_ISLNK %d, readlinkat(fd, \"\") %zd '%s', followed open regular %d", lnk,
	    lnk2, n, n >= 0 ? buf : "", follow);
	return lnk && lnk2 && n == 3 && !memcmp(buf, "opf", 3) && follow;
}

/* A FIFO opened O_PATH is not opened: no wait for a writer. */
static int row_opath_fifo(const char *dir)
{
	char f[512];
	snprintf(f, sizeof f, "%s/opfifo", dir);
	unlink(f);
	if (mkfifo(f, 0644) != 0) { WHY("mkfifo: %s", strerror(errno)); return 0; }
	int fd = open(f, O_PATH);
	int e = errno;
	struct stat st;
	int fifo = fd >= 0 && fstat(fd, &st) == 0 && S_ISFIFO(st.st_mode);
	char b;
	errno = 0;
	int rd = fd >= 0 && read(fd, &b, 1) == -1 && errno == EBADF;
	if (fd >= 0) close(fd);
	WHY("open %d (%s), fstat S_ISFIFO %d, read EBADF %d", fd, fd < 0 ? strerror(e) : "-", fifo, rd);
	return fifo && rd;
}

/* The child side of row_opath_identity: argv = fd dev ino. */
static int opath_child(char **argv)
{
	int fd = atoi(argv[0]);
	struct stat st;
	if (fstat(fd, &st) != 0) return 10;
	if ((unsigned long long)st.st_dev != strtoull(argv[1], 0, 10) ||
	    (unsigned long long)st.st_ino != strtoull(argv[2], 0, 10)) return 11;
	int fl = fcntl(fd, F_GETFL);
	if (fl == -1 || (fl & O_PATH) != O_PATH) return 12;
	char b;
	errno = 0;
	if (!(read(fd, &b, 1) == -1 && errno == EBADF)) return 13;
	return 0;
}

/* The descriptor stays a path descriptor for the same object through dup,
 * fork and exec. fork is per artifact: where it is honestly refused
 * (ENOSYS/ENOTSUP, a program not linked fork-capable) that leg is reported
 * as not run, never as passed. */
static int row_opath_identity(const char *dir, const char *self)
{
	char f[512], fds[16], dev[32], ino[32];
	snprintf(f, sizeof f, "%s/opid", dir);
	close(open(f, O_CREAT | O_WRONLY | O_TRUNC, 0644));
	int fd = open(f, O_PATH);
	if (fd < 0) { WHY("open(O_PATH): %s", strerror(errno)); return 0; }
	struct stat st, sd;
	fstat(fd, &st);
	int d = dup(fd);
	int fl = d >= 0 ? fcntl(d, F_GETFL) : -1;
	int dup_ok = d >= 0 && fstat(d, &sd) == 0 && sd.st_ino == st.st_ino && fl != -1 && (fl & O_PATH) == O_PATH;
	if (d >= 0) close(d);
	snprintf(fds, sizeof fds, "%d", fd);
	snprintf(dev, sizeof dev, "%llu", (unsigned long long)st.st_dev);
	snprintf(ino, sizeof ino, "%llu", (unsigned long long)st.st_ino);
	int code[2] = {-1, -1}, fork_refused = 0;
	for (int i = 0; i < 2; i++) {
		char *a[] = {(char *)self, "--opath-child", fds, dev, ino, 0};
		pid_t p = i ? vfork() : fork();
		if (p == 0) {
			if (i) { execv(self, a); _exit(127); }
			_exit(opath_child(a + 2));
		}
		int s = 0;
		if (p > 0 && waitpid(p, &s, 0) == p && WIFEXITED(s)) code[i] = WEXITSTATUS(s);
		else if (p < 0 && i == 0 && (errno == ENOSYS || errno == ENOTSUP)) fork_refused = 1;
		else if (p < 0) code[i] = -1000 - errno;
	}
	close(fd);
	WHY("dup %d, fork child %d%s, exec child %d (want 0)", dup_ok, code[0],
	    fork_refused ? " (fork refused: leg not run)" : "", code[1]);
	return dup_ok && (fork_refused || code[0] == 0) && code[1] == 0;
}

/* The corrected linkat oracle (#B16 r3), AT_EMPTY_PATH form. Hard links to
 * directories are refused, so a directory cannot be the positive control:
 * on a directory O_PATH fd it fails EPERM. On a regular file its capability
 * rule has moved across kernels (CAP_DAC_READ_SEARCH, then the opener's own
 * credentials), so the expected result is the one the pinned Docker Debian
 * 37e6c80085f8 gives on its kernel (7.0.14), measured: a link to the same
 * inode. */
static int row_opath_linkat(const char *dir)
{
	char f[512], d[512], nf[512], nd[512];
	snprintf(f, sizeof f, "%s/opf", dir);
	snprintf(d, sizeof d, "%s/opd", dir);
	snprintf(nf, sizeof nf, "%s/op_elink", dir);
	snprintf(nd, sizeof nd, "%s/op_dlink", dir);
	unlink(nf);
	int fd = open(f, O_PATH), dd = open(d, O_PATH | O_DIRECTORY);
	if (fd < 0 || dd < 0) { WHY("open(O_PATH): %s", strerror(errno)); return 0; }
	struct stat sf, sn;
	fstat(fd, &sf);
	errno = 0;
	int r1 = linkat(fd, "", AT_FDCWD, nf, AT_EMPTY_PATH), e1 = errno;
	int same = r1 == 0 && stat(nf, &sn) == 0 && sn.st_ino == sf.st_ino && S_ISREG(sn.st_mode);
	errno = 0;
	int r2 = linkat(dd, "", AT_FDCWD, nd, AT_EMPTY_PATH), e2 = errno;
	errno = 0;
	int r3 = linkat(fd, "", AT_FDCWD, nd, 0), e3 = errno;
	close(fd); close(dd);
	WHY("file %d (%s) same inode %d; directory %d (%s), want EPERM; empty path without the flag %d (%s), want ENOENT",
	    r1, strerror(e1), same, r2, strerror(e2), r3, strerror(e3));
	return same && r2 == -1 && e2 == EPERM && r3 == -1 && e3 == ENOENT;
}

/* The same oracle's /proc form, the open(2) idiom that needs no capability:
 * linkat(AT_FDCWD, "/proc/self/fd/N", ..., AT_SYMLINK_FOLLOW) links a regular
 * file opened O_PATH and fails EPERM on a directory; and /proc/self/fd/N
 * names the object after a rename. */
static int row_opath_proc_fd(const char *dir)
{
	char f[512], g[512], d[512], nf[512], nd[512], pp[64], pd[64], tgt[600];
	snprintf(f, sizeof f, "%s/opf", dir);
	snprintf(g, sizeof g, "%s/opf_renamed", dir);
	snprintf(d, sizeof d, "%s/opd", dir);
	snprintf(nf, sizeof nf, "%s/op_plink", dir);
	snprintf(nd, sizeof nd, "%s/op_pdlink", dir);
	unlink(nf);
	int fd = open(f, O_PATH), dd = open(d, O_PATH | O_DIRECTORY);
	if (fd < 0 || dd < 0) { WHY("open(O_PATH): %s", strerror(errno)); return 0; }
	snprintf(pp, sizeof pp, "/proc/self/fd/%d", fd);
	snprintf(pd, sizeof pd, "/proc/self/fd/%d", dd);
	struct stat sf, sn;
	fstat(fd, &sf);
	errno = 0;
	int r1 = linkat(AT_FDCWD, pp, AT_FDCWD, nf, AT_SYMLINK_FOLLOW), e1 = errno;
	int same = r1 == 0 && stat(nf, &sn) == 0 && sn.st_ino == sf.st_ino && S_ISREG(sn.st_mode);
	errno = 0;
	int r2 = linkat(AT_FDCWD, pd, AT_FDCWD, nd, AT_SYMLINK_FOLLOW), e2 = errno;
	rename(f, g);
	ssize_t n = readlink(pp, tgt, sizeof tgt - 1);
	int e3 = errno;
	if (n >= 0) tgt[n] = 0;
	rename(g, f);
	size_t gl = strlen("/opf_renamed");
	int named = n >= (ssize_t)gl && !strcmp(tgt + n - gl, "/opf_renamed");
	close(fd); close(dd);
	WHY("file %d (%s) same inode %d; directory %d (%s), want EPERM; after rename -> '%s'", r1, strerror(e1), same, r2,
	    strerror(e2), n >= 0 ? tgt : strerror(e3));
	return same && r2 == -1 && e2 == EPERM && named;
}

/* firebox#R4G: utimensat(fd, NULL, times, 0) sets fd's own times, and with a
 * flag it is EINVAL. musl's futimens is that call, and so is Rust's filetime on
 * musl: cargo's crate unpack failed "failed to set mtime ... os error 2". */
static int row_utimensat_fd_null(const char *dir)
{
	char p[512];
	snprintf(p, sizeof p, "%s/ut_fd", dir);
	int fd = open(p, O_CREAT | O_RDWR | O_TRUNC, 0644);
	if (fd < 0) { WHY("open: %s", strerror(errno)); return 0; }
	struct timespec t[2] = {{1000000, 0}, {1234567, 0}};
	struct timeval tv[2] = {{1000000, 0}, {2345678, 0}};
	struct stat s1, s2;
	errno = 0;
	int r1 = utimensat(fd, NULL, t, 0), e1 = errno;
	fstat(fd, &s1);
	errno = 0;
	int r2 = futimesat(fd, NULL, tv), e2 = errno;
	fstat(fd, &s2);
	errno = 0;
	int r3 = utimensat(fd, NULL, t, AT_SYMLINK_NOFOLLOW), e3 = errno;
	close(fd);
	WHY("utimensat %d (%s) mtime %lld (want 1234567); futimesat %d (%s) mtime %lld (want 2345678); "
	    "with a flag %d (%s), want EINVAL", r1, strerror(e1), (long long)s1.st_mtime, r2, strerror(e2),
	    (long long)s2.st_mtime, r3, strerror(e3));
	return r1 == 0 && s1.st_mtime == 1234567 && r2 == 0 && s2.st_mtime == 2345678 && r3 == -1 && e3 == EINVAL;
}

/* firebox#R4G: a NULL pathname is EFAULT in every *at() call. wasm address 0
 * is readable, so libc read it as "": ENOENT, or with AT_EMPTY_PATH a link of
 * the descriptor's file (a false success). */
static const char *volatile null_path;
static int row_at_null_path(const char *dir)
{
	char p[512], n[512];
	snprintf(p, sizeof p, "%s/np_f", dir);
	snprintf(n, sizeof n, "%s/np_link", dir);
	unlink(n);
	int fd = open(p, O_CREAT | O_RDWR | O_TRUNC, 0644);
	if (fd < 0) { WHY("open: %s", strerror(errno)); return 0; }
	struct stat st;
	errno = 0;
	int r1 = linkat(fd, null_path, AT_FDCWD, n, AT_EMPTY_PATH), e1 = errno;
	int made = stat(n, &st) == 0;
	errno = 0;
	int r2 = openat(AT_FDCWD, null_path, O_RDONLY), e2 = errno;
	errno = 0;
	int r3 = fstatat(fd, null_path, &st, 0), e3 = errno;
	errno = 0;
	int r4 = utimensat(AT_FDCWD, null_path, NULL, 0), e4 = errno;
	errno = 0;
	int r5 = fchownat(fd, null_path, -1, -1, AT_EMPTY_PATH), e5 = errno;
	close(fd);
	WHY("linkat %d (%s) made a link %d; openat %d (%s); fstatat %d (%s); utimensat(AT_FDCWD) %d (%s); "
	    "fchownat %d (%s); want EFAULT", r1, strerror(e1), made, r2, strerror(e2), r3, strerror(e3), r4,
	    strerror(e4), r5, strerror(e5));
	return r1 == -1 && e1 == EFAULT && !made && r2 == -1 && e2 == EFAULT && r3 == -1 && e3 == EFAULT &&
	       r4 == -1 && e4 == EFAULT && r5 == -1 && e5 == EFAULT;
}

/* firebox#R4G: AT_EMPTY_PATH with "" names the descriptor itself in fchownat,
 * fchmodat (fchmodat2), utimensat and faccessat (faccessat2); with any other
 * pathname the flag changes nothing. */
static int row_at_empty_path_self(const char *dir)
{
	char p[512];
	snprintf(p, sizeof p, "%s/ep_f", dir);
	int fd = open(p, O_CREAT | O_RDWR | O_TRUNC, 0644);
	int dd = open(dir, O_PATH | O_DIRECTORY);
	if (fd < 0 || dd < 0) { WHY("open: %s", strerror(errno)); return 0; }
	struct timespec t[2] = {{1000000, 0}, {3456789, 0}};
	struct stat sf, sd;
	int r1 = fchownat(fd, "", -1, -1, AT_EMPTY_PATH);
	int r2 = fchmodat(fd, "", 0640, AT_EMPTY_PATH);
	int r3 = utimensat(fd, "", t, AT_EMPTY_PATH);
	int r4 = faccessat(fd, "", F_OK, AT_EMPTY_PATH);
	fstat(fd, &sf);
	int r5 = utimensat(dd, "", t, AT_EMPTY_PATH);
	int r6 = faccessat(dd, "", W_OK, AT_EMPTY_PATH);
	int r7 = fchownat(dd, "", -1, -1, AT_EMPTY_PATH);
	fstat(dd, &sd);
	int r8 = utimensat(AT_FDCWD, p, t, AT_EMPTY_PATH);
	errno = 0;
	int r9 = fchownat(fd, "", -1, -1, 0), e9 = errno;
	close(fd); close(dd);
	WHY("file: chown %d chmod %d (mode %o) utimens %d (mtime %lld) access %d; O_PATH dir: utimens %d (mtime %lld) "
	    "access %d chown %d; named path with the flag %d; \"\" without it %d (%s), want ENOENT",
	    r1, r2, (unsigned)(sf.st_mode & 0777), r3, (long long)sf.st_mtime, r4, r5, (long long)sd.st_mtime, r6, r7,
	    r8, r9, strerror(e9));
	return !r1 && !r2 && (sf.st_mode & 0777) == 0640 && !r3 && sf.st_mtime == 3456789 && !r4 && !r5 &&
	       sd.st_mtime == 3456789 && !r6 && !r7 && !r8 && r9 == -1 && e9 == ENOENT;
}

/* The shapes #FFB owns: a self-reference the host has no route for. */
static int row_at_empty_path_host(const char *dir)
{
	char p[512];
	snprintf(p, sizeof p, "%s/ep_f", dir);
	int fd = open(p, O_RDONLY), pf = open(p, O_PATH);
	if (fd < 0 || pf < 0) { WHY("open: %s", strerror(errno)); return 0; }
	errno = 0;
	int r1 = faccessat(fd, "", R_OK, AT_EMPTY_PATH), e1 = errno;
	errno = 0;
	int r2 = fchmodat(pf, "", 0644, AT_EMPTY_PATH), e2 = errno;
	close(fd); close(pf);
	WHY("faccessat(file, R_OK) %d (%s); fchmodat(O_PATH file) %d (%s); want 0", r1, strerror(e1), r2, strerror(e2));
	return r1 == 0 && r2 == 0;
}

/* firebox#47K: a vfork child is a new task. A signal that pends on it (sent
 * while blocked) is the child's and ends with it; the parent's pending set is
 * what it was. The pending set is libc memory the child shares, and the
 * parent used to read the child's SIGUSR1 pending after it had exited. A
 * signal pending on the PARENT before the vfork is still pending after. */
static int row_vfork_child_pending(void)
{
	sigset_t set, old, pend;
	sigemptyset(&set);
	sigaddset(&set, SIGUSR1);
	sigaddset(&set, SIGUSR2);
	sigprocmask(SIG_BLOCK, &set, &old);
	kill(getpid(), SIGUSR2); /* the parent's own, pending across the window */
	int st = -1;
	pid_t p = vfork();
	if (p == 0) {
		sigset_t cp;
		sigpending(&cp);
		/* The child starts with nothing pending (clone(2)). */
		if (sigismember(&cp, SIGUSR2)) _exit(21);
		kill(getpid(), SIGUSR1);
		_exit(0);
	}
	if (p < 0) { WHY("vfork: %s", strerror(errno)); sigprocmask(SIG_SETMASK, &old, 0); return 0; }
	waitpid(p, &st, 0);
	sigpending(&pend);
	int usr1 = sigismember(&pend, SIGUSR1), usr2 = sigismember(&pend, SIGUSR2);
	/* Take the parent's SIGUSR2 without running a default action. */
	int got = 0;
	sigset_t only2;
	sigemptyset(&only2);
	sigaddset(&only2, SIGUSR2);
	if (usr2) sigwait(&only2, &got);
	signal(SIGUSR1, SIG_IGN);
	sigprocmask(SIG_SETMASK, &old, 0);
	signal(SIGUSR1, SIG_DFL);
	WHY("child status %x (want 0); parent pending: child's SIGUSR1 %d (want 0), its own SIGUSR2 %d (want 1)",
	    st, usr1, usr2);
	return st == 0 && usr1 == 0 && usr2 == 1;
}

/* firebox#47K: a vfork child may itself vfork (it is an ordinary task). The
 * host used to refuse the second one, ENOTSUP. */
static int row_vfork_nested(void)
{
	int st = -1;
	pid_t p = vfork();
	if (p == 0) {
		int st2 = -1;
		pid_t q = vfork();
		if (q == 0) _exit(3);
		if (q < 0) _exit(100);
		waitpid(q, &st2, 0);
		_exit(WIFEXITED(st2) ? WEXITSTATUS(st2) + 10 : 99);
	}
	if (p < 0) { WHY("vfork: %s", strerror(errno)); return 0; }
	waitpid(p, &st, 0);
	WHY("child status %x (want exit 13)", st);
	return WIFEXITED(st) && WEXITSTATUS(st) == 13;
}

/* firebox#F8F, #TB5: a vfork child that dies before _exit or exec (a signal's
 * default action here) is a dead child and nothing more: the parent returns
 * from vfork() and reaps the signal. The parent used to end with it. */
static int row_vfork_child_death(void)
{
	int st = -1;
	pid_t p = vfork();
	if (p == 0) {
		kill(getpid(), SIGTERM);
		_exit(0);
	}
	if (p < 0) { WHY("vfork: %s", strerror(errno)); return 0; }
	waitpid(p, &st, 0);
	WHY("child status %x (want killed by SIGTERM)", st);
	return WIFSIGNALED(st) && WTERMSIG(st) == SIGTERM;
}

static void on_alarm(int sig) { (void)sig; }

/* The rows below write /etc/services and /etc/resolv.conf and put them back:
 * run the suite as root, in a container of its own. */
struct saved { const char *path; int there, len; char text[1 << 16]; };

static int etc_write(const char *path, const char *text, int len)
{
	int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
	int ok = fd >= 0 && write(fd, text, len) == len;
	if (fd >= 0) close(fd);
	return ok;
}

static struct saved *etc_replace(const char *path, const char *text)
{
	struct saved *old = calloc(1, sizeof *old);
	int fd = open(path, O_RDONLY);
	old->path = path;
	if (fd >= 0) {
		old->there = 1;
		old->len = read(fd, old->text, sizeof old->text);
		close(fd);
	}
	if (text) etc_write(path, text, strlen(text));
	else unlink(path);
	return old;
}

static void etc_restore(struct saved *old)
{
	if (old->there) etc_write(old->path, old->text, old->len);
	else unlink(old->path);
	free(old);
}

static const char own_services[] = "# own list\nown-first 4710/udp\nown-service\t4711/tcp own-alias # a comment\nhttp 80/tcp\n";

/* A service is what /etc/services says, no more and no less. */
static int row_services_by_name(void)
{
	struct saved *old = etc_replace("/etc/services", own_services);
	struct servent *e = getservbyname("own-service", "tcp");
	int own = e ? ntohs(e->s_port) : -1;
	e = getservbyname("own-alias", 0);
	int alias = e ? ntohs(e->s_port) : -1;
	int gone = !getservbyname("https", "tcp");
	struct addrinfo hints = {.ai_family = AF_INET, .ai_socktype = SOCK_STREAM}, *ai = 0;
	int r = getaddrinfo("127.0.0.1", "own-service", &hints, &ai);
	int port = r ? -1 : ntohs(((struct sockaddr_in *)ai->ai_addr)->sin_port);
	etc_restore(old);
	snprintf(detail, sizeof detail, "own-service %d, own-alias %d, https %s, getaddrinfo %d port %d", own, alias, gone ? "none" : "found", r, port);
	return own == 4711 && alias == 4711 && gone && !r && port == 4711;
}

static int row_services_no_file(void)
{
	struct saved *old = etc_replace("/etc/services", 0);
	int none = !getservbyname("http", "tcp") && !getservbyport(htons(80), "tcp");
	struct addrinfo hints = {.ai_family = AF_INET, .ai_socktype = SOCK_STREAM}, *ai = 0;
	int r = getaddrinfo("127.0.0.1", "http", &hints, &ai);
	etc_restore(old);
	snprintf(detail, sizeof detail, "http %s, getaddrinfo %d", none ? "none" : "found", r);
	return none && r == EAI_SERVICE;
}

static int row_getservbyport(void)
{
	struct saved *old = etc_replace("/etc/services", own_services);
	struct servent *e = getservbyport(htons(4711), "tcp");
	int own = e && !strcmp(e->s_name, "own-service") && e->s_port == htons(4711);
	e = getservbyport(htons(4710), 0);
	int udp = e && !strcmp(e->s_name, "own-first") && !strcmp(e->s_proto, "udp");
	int none = !getservbyport(htons(4712), "tcp") && !getservbyport(htons(4711), "udp");
	etc_restore(old);
	snprintf(detail, sizeof detail, "4711/tcp %d, 4710 %d, not listed %d", own, udp, none);
	return own && udp && none;
}

static int row_getnameinfo_service(void)
{
	struct saved *old = etc_replace("/etc/services", own_services);
	struct sockaddr_in a = {.sin_family = AF_INET, .sin_port = htons(4711), .sin_addr.s_addr = htonl(0x7f000001)};
	char name[64] = "", udp[64] = "", number[64] = "";
	int r = getnameinfo((void *)&a, sizeof a, 0, 0, name, sizeof name, 0);
	r |= getnameinfo((void *)&a, sizeof a, 0, 0, udp, sizeof udp, NI_DGRAM);
	r |= getnameinfo((void *)&a, sizeof a, 0, 0, number, sizeof number, NI_NUMERICSERV);
	etc_restore(old);
	snprintf(detail, sizeof detail, "%d: tcp %s, udp %s, numeric %s", r, name, udp, number);
	return !r && !strcmp(name, "own-service") && !strcmp(udp, "4711") && !strcmp(number, "4711");
}

/* A name server that answers one question: 5.0.77.10.in-addr.arpa is own.test.
 * A second one in the list can't be reached when there is no network. */
static int row_getnameinfo_reverse(void)
{
	int fd = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
	struct sockaddr_in here = {.sin_family = AF_INET, .sin_port = htons(53), .sin_addr.s_addr = htonl(0x7f000001)};
	if (bind(fd, (void *)&here, sizeof here)) {
		snprintf(detail, sizeof detail, "bind 53: %s", strerror(errno));
		close(fd);
		return 0;
	}
	pid_t server = fork();
	if (!server) {
		static const unsigned char answer[] = {0xc0, 12, 0, 12, 0, 1, 0, 0, 0, 60, 0, 10, 3, 'o', 'w', 'n', 4, 't', 'e', 's', 't', 0};
		alarm(20);
		for (;;) {
			unsigned char q[600];
			struct sockaddr_in from;
			socklen_t len = sizeof from;
			int n = recvfrom(fd, q, 512, 0, (void *)&from, &len), at = 12;
			if (n < 17) continue;
			while (at < n && q[at]) at += q[at] + 1;
			at += 5;
			q[2] = 0x81;
			q[3] = 0x80;
			q[7] = 1;
			q[8] = q[9] = q[10] = q[11] = 0;
			memcpy(q + at, answer, sizeof answer);
			sendto(fd, q, at + sizeof answer, 0, (void *)&from, len);
		}
	}
	close(fd);
	struct saved *old = etc_replace("/etc/resolv.conf", "nameserver 192.0.2.1\nnameserver 127.0.0.1\n");
	struct sockaddr_in a = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(0x0a4d0005)};
	char name[256] = "", number[256] = "";
	int r = getnameinfo((void *)&a, sizeof a, name, sizeof name, 0, 0, NI_NAMEREQD);
	int r2 = getnameinfo((void *)&a, sizeof a, number, sizeof number, 0, 0, NI_NUMERICHOST);
	etc_restore(old);
	kill(server, SIGKILL);
	waitpid(server, 0, 0);
	snprintf(detail, sizeof detail, "%d %s, numeric %d %s", r, name, r2, number);
	return !r && !strcmp(name, "own.test") && !r2 && !strcmp(number, "10.77.0.5");
}

/* Name servers of which none, or not every one, can be reached. Run the suite
 * without a network (docker --network none; Firebox has none by default): with
 * one, 192.0.2.1 takes the packet and dns_unreachable is skipped. musl itself
 * waits 5 seconds there; glibc and this libc do not. */
static double seconds(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec + t.tv_nsec / 1e9;
}

static int no_network(void)
{
	struct sockaddr_in a = {.sin_family = AF_INET, .sin_port = htons(53), .sin_addr.s_addr = htonl(0xc0000201)};
	int fd = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
	int r = sendto(fd, "x", 1, 0, (void *)&a, sizeof a) < 0 && errno == ENETUNREACH;
	close(fd);
	return r;
}

static int reverse(char *name, int len)
{
	struct sockaddr_in a = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(0x0a4d0005)};
	return getnameinfo((void *)&a, sizeof a, name, len, 0, 0, NI_NAMEREQD);
}

static int row_dns_unreachable(void)
{
	struct saved *old = etc_replace("/etc/resolv.conf", "nameserver 192.0.2.1\nnameserver 192.0.2.2\n");
	char name[256];
	unsigned char answer[512];
	struct addrinfo hints = {.ai_socktype = SOCK_STREAM}, *ai = 0;
	double t = seconds();
	int back = reverse(name, sizeof name);
	int forward = getaddrinfo("own.test", "80", &hints, &ai);
	int query = res_query("own.test", 1, 1, answer, sizeof answer), why = h_errno;
	t = seconds() - t;
	etc_restore(old);
	snprintf(detail, sizeof detail, "getnameinfo %d, getaddrinfo %d, res_query %d h_errno %d, %.1f s", back, forward, query, why, t);
	return back == EAI_AGAIN && forward == EAI_AGAIN && query == -1 && why == TRY_AGAIN && t < 1.5;
}

/* A server that is there and says nothing: every try is sent, all the time is
 * waited, whether or not another server can be reached. (musl waits as well, but
 * then says there is no such name.) */
static int row_dns_silent(void)
{
	int fd = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0), got = 0;
	struct sockaddr_in here = {.sin_family = AF_INET, .sin_port = htons(53), .sin_addr.s_addr = htonl(0x7f000001)};
	if (bind(fd, (void *)&here, sizeof here)) {
		snprintf(detail, sizeof detail, "bind 53: %s", strerror(errno));
		close(fd);
		return 0;
	}
	struct saved *old = etc_replace("/etc/resolv.conf", "nameserver 192.0.2.1\nnameserver 127.0.0.1\noptions timeout:2 attempts:2\n");
	char name[256], packet[600];
	double t = seconds();
	int r = reverse(name, sizeof name);
	t = seconds() - t;
	while (recv(fd, packet, sizeof packet, 0) > 0) got++;
	close(fd);
	etc_restore(old);
	snprintf(detail, sizeof detail, "%d after %.1f s, %d queries arrived", r, t, got);
	return r == EAI_AGAIN && t > 1.8 && got == 2;
}

/* The scope of a link-local address is an interface's name, in both directions. */
static int row_scope_name(void)
{
	char ifname[IF_NAMESIZE], want[80], got[80] = "", number[80] = "";
	if (!if_indextoname(1, ifname)) {
		snprintf(detail, sizeof detail, "interface 1: %s", strerror(errno));
		return 0;
	}
	snprintf(want, sizeof want, "fe80::1%%%s", ifname);
	struct sockaddr_in6 a = {.sin6_family = AF_INET6, .sin6_scope_id = 1};
	inet_pton(AF_INET6, "fe80::1", &a.sin6_addr);
	int r = getnameinfo((void *)&a, sizeof a, got, sizeof got, 0, 0, NI_NUMERICHOST);
	a.sin6_scope_id = 77;
	r |= getnameinfo((void *)&a, sizeof a, number, sizeof number, 0, 0, NI_NUMERICHOST);
	snprintf(detail, sizeof detail, "%d: %s for %s, %s for scope 77", r, got, want, number);
	return !r && !strcmp(got, want) && !strcmp(number, "fe80::1%77");
}

static int row_scope_name_lookup(void)
{
	char ifname[IF_NAMESIZE] = "", text[80];
	if_indextoname(1, ifname);
	snprintf(text, sizeof text, "fe80::1%%%s", ifname);
	struct addrinfo hints = {.ai_flags = AI_NUMERICHOST, .ai_socktype = SOCK_STREAM}, *ai = 0;
	int r = getaddrinfo(text, 0, &hints, &ai);
	int scope = r ? -1 : (int)((struct sockaddr_in6 *)ai->ai_addr)->sin6_scope_id;
	snprintf(detail, sizeof detail, "%s: %d, scope %d", text, r, scope);
	return !r && scope == 1;
}

/* An error number is not negative: -2 is no other name for ENOENT. */
static int row_strerror_negative(void)
{
	char two[128];
	snprintf(two, sizeof two, "%s", strerror(ENOENT));
	snprintf(detail, sizeof detail, "strerror(-ENOENT) is \"%s\"", strerror(-ENOENT));
	return strcmp(two, strerror(-ENOENT)) != 0;
}

/* thrd_sleep: -1 for a signal, another negative value for an error. */
static void on_usr1(int sig) { (void)sig; }
static int row_thrd_sleep(void)
{
	struct sigaction sa = {.sa_handler = on_usr1}, old;
	sigaction(SIGUSR1, &sa, &old);
	pid_t self = getpid(), child = fork();
	if (!child) {
		usleep(300000);
		kill(self, SIGUSR1);
		_exit(0);
	}
	struct timespec two = {2, 0}, left = {0}, bad = {0, 2000000000};
	int hit = thrd_sleep(&two, &left), wrong = thrd_sleep(&bad, 0);
	waitpid(child, 0, 0);
	sigaction(SIGUSR1, &old, 0);
	snprintf(detail, sizeof detail, "a signal: %d, %d s left; invalid: %d", hit, (int)left.tv_sec, wrong);
	return hit == -1 && left.tv_sec == 1 && wrong < -1;
}

/* scandir without a comparison function doesn't sort. */
static int row_scandir_unsorted(const char *dir)
{
	char path[600];
	snprintf(path, sizeof path, "%s/scandir", dir);
	mkdir(path, 0755);
	for (int i = 0; i < 3; i++) {
		snprintf(path, sizeof path, "%s/scandir/%d", dir, i);
		close(open(path, O_WRONLY | O_CREAT, 0644));
	}
	snprintf(path, sizeof path, "%s/scandir", dir);
	struct dirent **list = 0;
	int n = scandir(path, &list, 0, 0), seen = 0;
	for (int i = 0; i < n; i++) {
		if (list[i]->d_name[0] >= '0' && list[i]->d_name[0] < '3') seen |= 1 << (list[i]->d_name[0] - '0');
		free(list[i]);
	}
	free(list);
	snprintf(detail, sizeof detail, "%d entries, seen %#x", n, seen);
	return n == 5 && seen == 7;
}

/* After the program's own sbrk(3), malloc keeps out of what sbrk gives the
 * program, and blocks that are freed at once don't add up. musl on Linux
 * refuses every sbrk but sbrk(0). */
static int row_malloc_after_odd_sbrk(void)
{
	int status = -1;
	pid_t pid = fork();
	if (!pid) {
		free(malloc(1000));
		if (sbrk(3) == (void *)-1) _exit(0);
		void *before = sbrk(0);
		for (int i = 0; i < 100000 && sbrk(0) == before; i++) if (!malloc(5000)) _exit(1);
		unsigned char *own = sbrk(64);
		memset(own, 0xee, 64);
		char *start = sbrk(0);
		for (int i = 1; i < 300; i++) {
			char *volatile p = malloc(i * 20011);
			if (!p) _exit(1);
			free(p);
		}
		for (int i = 0; i < 64; i++) if (own[i] != 0xee) _exit(2);
		_exit((char *)sbrk(0) - start > 5 * 300 * 20011 ? 3 : 0);
	}
	waitpid(pid, &status, 0);
	snprintf(detail, sizeof detail, "status %#x: 1 no memory, 2 malloc wrote into the program's block, 3 the heap grew without end", status);
	return status == 0;
}

/* A live mapping counts towards RLIMIT_DATA. Under 256 MB, with 200 MB mapped,
 * Alpine gives 55 blocks of 1 MB. */
static int row_data_limit_with_mmap(void)
{
	int status = -1;
	pid_t pid = fork();
	if (!pid) {
		if (mmap(0, 200 << 20, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0) == MAP_FAILED) _exit(100);
		if (setrlimit(RLIMIT_DATA, &(struct rlimit){256 << 20, 256 << 20})) _exit(101);
		int n = 0;
		for (void *volatile p; n < 99 && (p = malloc(1 << 20)); ) n++;
		_exit(n);
	}
	waitpid(pid, &status, 0);
	int n = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
	snprintf(detail, sizeof detail, "%d blocks of 1 MB beside a mapping of 200 MB, under a limit of 256 MB", n);
	return n >= 53 && n <= 57;
}

/* A malloc that is refused leaves the break where it was, an odd one too. */
static int row_refused_malloc_keeps_break(void)
{
	int status = -1;
	pid_t pid = fork();
	if (!pid) {
		if (sbrk(1) == (void *)-1) _exit(0);
		for (int i = 0; i < 9; i++) {
			char *before = sbrk(0);
			void *volatile p = malloc(PTRDIFF_MAX / 4 * 3);
			if (!p) _exit((char *)sbrk(0) == before ? 0 : 1);
			sbrk(1);
		}
		_exit(2);
	}
	waitpid(pid, &status, 0);
	snprintf(detail, sizeof detail, "status %#x: 1 the break moved, 2 never refused", status);
	return status == 0;
}

/* One thread calls sbrk while others are in malloc: every byte has one owner. */
static atomic_int sbrk_stop, sbrk_bad;
static void *malloc_beside_sbrk(void *seed)
{
	unsigned s = (uintptr_t)seed;
	unsigned char *b[64] = {0};
	int n[64];
	for (int i; !sbrk_stop; ) {
		i = rand_r(&s) % 64;
		for (int j = 0; b[i] && j < n[i]; j++) if (b[i][j] != i + 1) sbrk_bad = 1;
		free(b[i]);
		n[i] = 1 + rand_r(&s) % 60000;
		if ((b[i] = malloc(n[i]))) memset(b[i], i + 1, n[i]);
	}
	return 0;
}
static int row_sbrk_beside_malloc(void)
{
	int status = -1;
	pid_t pid = fork();
	if (!pid) {
		static unsigned char *own[4000];
		pthread_t t[4];
		alarm(60);
		for (int i = 0; i < 4; i++) if (pthread_create(t + i, 0, malloc_beside_sbrk, (void *)(uintptr_t)(i + 1))) _exit(4);
		int k = 0;
		for (; k < 4000 && (own[k] = sbrk(1 + k % 200)) != (void *)-1; k++) {
			memset(own[k], 0xee, 1 + k % 200);
			if (k % 4 == 0) nanosleep(&(struct timespec){0, 200000}, 0);
		}
		sbrk_stop = 1;
		for (int i = 0; i < 4; i++) pthread_join(t[i], 0);
		for (int i = 0; i < k; i++) for (int j = 0; j < 1 + i % 200; j++) if (own[i][j] != 0xee) _exit(2);
		_exit(sbrk_bad ? 3 : 0);
	}
	waitpid(pid, &status, 0);
	snprintf(detail, sizeof detail, "status %#x: 2 sbrk's block overwritten, 3 malloc's", status);
	return status == 0;
}

/* A thread that is refused a block past the limit takes nothing from the others. */
static atomic_int asker_on, asker_stop;
static void *ask_too_much(void *unused)
{
	(void)unused;
	while (!asker_stop) { sbrk(1 << 30); asker_on = 1; }
	return 0;
}
static int row_refused_sbrk_beside_malloc(void)
{
	int status = -1;
	pid_t pid = fork();
	if (!pid) {
		pthread_t t;
		if (setrlimit(RLIMIT_DATA, &(struct rlimit){256 << 20, 256 << 20})) _exit(101);
		if (pthread_create(&t, 0, ask_too_much, 0)) _exit(102);
		while (!asker_on) sched_yield();
		int refused = 0;
		for (int i = 0; i < 1000; i++) if (!malloc(100000)) refused++;
		asker_stop = 1;
		pthread_join(t, 0);
		_exit(refused ? 1 : 0);
	}
	waitpid(pid, &status, 0);
	snprintf(detail, sizeof detail, "status %#x: 1 malloc was refused below the limit", status);
	return status == 0;
}

/* RLIMIT_DATA is an amount: memory that was mapped and given back before
 * doesn't count. */
static int row_data_limit_after_mmap(void)
{
	int status = -1;
	pid_t pid = fork();
	if (!pid) {
		size_t size = 64 << 20;
		void *map = mmap(0, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
		if (map == MAP_FAILED) _exit(100);
		munmap(map, size);
		if (setrlimit(RLIMIT_DATA, &(struct rlimit){64 << 20, 64 << 20})) _exit(101);
		int n = 0;
		for (void *volatile p; n < 99 && (p = malloc(1 << 20)); ) n++;
		_exit(n);
	}
	waitpid(pid, &status, 0);
	int n = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
	snprintf(detail, sizeof detail, "%d blocks of 1 MB under a limit of 64 MB", n);
	return n >= 60 && n <= 64;
}

/* A zone file of version 1 has no rule for the time after its last change:
 * the last change holds.
 * Linux passes; musl itself (Alpine, 7813e911) does not. */
static int row_tz_version_1(const char *dir)
{
	static const unsigned char zone[] = "TZif\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0"
		"\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\2\0\0\0\3\0\0\0\14"
		"\5\365\341\0\6\216\167\200" "\1\2"
		"\0\0\7\320\0\0" "\0\0\34\40\1\4" "\0\0\16\20\0\10" "LMT\0OWS\0OWN";
	static const time_t times[] = {90000000, 105000000, 120000000};
	char path[600], got[3][40];
	snprintf(path, sizeof path, ":%s/zone1", dir);
	etc_write(path + 1, (const char *)zone, sizeof zone);
	const char *old = getenv("TZ");
	char *keep = old ? strdup(old) : 0;
	setenv("TZ", path, 1);
	tzset();
	int globals = timezone == -3600 && !strcmp(tzname[0], "OWN") && !strcmp(tzname[1], "OWS");
	for (int i = 0; i < 3; i++) {
		struct tm tm;
		localtime_r(&times[i], &tm);
		strftime(got[i], sizeof got[i], tm.tm_isdst ? "%z %Z summer" : "%z %Z", &tm);
	}
	snprintf(detail, sizeof detail, "%s, %s, %s; timezone %ld, tzname %s %s", got[0], got[1], got[2], timezone, tzname[0], tzname[1]);
	if (keep) setenv("TZ", keep, 1);
	else unsetenv("TZ");
	tzset();
	free(keep);
	return globals && !strcmp(got[0], "+0033 LMT") && !strcmp(got[1], "+0200 OWS summer") && !strcmp(got[2], "+0100 OWN");
}

/* fork() in an atexit handler: the child can start a thread and exit.
 * Linux passes; musl itself (Alpine, 7813e911) does not. */
static void *idle(void *arg) { pause(); return arg; }
static void fork_and_exit(void)
{
	pid_t child = fork();
	if (!child) {
		pthread_t t;
		pthread_create(&t, 0, idle, 0);
		exit(3);
	}
	int status = 0;
	for (int i = 0; i < 30 && !waitpid(child, &status, WNOHANG); i++) usleep(100000);
	if (!WIFEXITED(status) || WEXITSTATUS(status) != 3) kill(child, SIGKILL);
	_exit(WIFEXITED(status) && WEXITSTATUS(status) == 3 ? 7 : 1);
}

static int row_fork_in_atexit(void)
{
	pid_t child = fork();
	if (!child) {
		atexit(fork_and_exit);
		exit(0);
	}
	int status = 0;
	while (waitpid(child, &status, 0) < 0 && errno == EINTR);
	snprintf(detail, sizeof detail, "the child of the handler did not end with 3 (%#x)", status);
	return WIFEXITED(status) && WEXITSTATUS(status) == 7;
}

int main(int argc, char **argv)
{
	if (argc > 1 && !strcmp(argv[1], "--vfork-child")) return 9;
	if (argc > 1 && !strcmp(argv[1], "--vfork-state-child")) return vfork_state_child();
	if (argc > 4 && !strcmp(argv[1], "--opath-child")) return opath_child(argv + 2);
	struct sigaction sa = {0};
	sa.sa_handler = on_alarm; /* no SA_RESTART: the blocked call returns EINTR */
	sigaction(SIGALRM, &sa, NULL);
	const char *dir = argc > 1 ? argv[1] : "/tmp";
	const char *libdir = argc > 2 ? argv[2] : ".";
	ROW("so_domain_inet", row_so_domain(AF_INET, 2));
	ROW("so_domain_inet6", row_so_domain(AF_INET6, 10));
	ROW("so_domain_unix", row_so_domain(AF_UNIX, 1));
	ROW("so_type_seqpacket", row_so_type(SOCK_SEQPACKET, 5));
	ROW("so_type_stream", row_so_type(SOCK_STREAM, 1));
	ROW("so_type_dgram", row_so_type(SOCK_DGRAM, 2));
	ROW("sa_family_returns", row_inet_families());
	ROW("getaddrinfo_numeric", row_getaddrinfo("127.0.0.1", AF_INET));
	ROW("getaddrinfo_localhost", row_getaddrinfo("localhost", AF_INET));
	ROW("lookup_family_inet", row_lookup_family(AF_INET, "127.0.0.1", "::1"));
	ROW("lookup_family_inet6", row_lookup_family(AF_INET6, "::1", "127.0.0.1"));
#ifdef __wasm__
	ROW("lookup_family_other", row_lookup_family_other());
#endif
	ROW("services_by_name", row_services_by_name());
	ROW("services_no_file", row_services_no_file());
	ROW("getservbyport", row_getservbyport());
	ROW("getnameinfo_service", row_getnameinfo_service());
	ROW("getnameinfo_reverse", row_getnameinfo_reverse());
	if (no_network()) ROW("dns_unreachable", row_dns_unreachable());
	else printf("skipped dns_unreachable: there is a network\n");
	ROW("dns_silent", row_dns_silent());
	ROW("getnameinfo_scope_name", row_scope_name());
	ROW("getaddrinfo_scope_name", row_scope_name_lookup());
	ROW("getifaddrs_sa_family", row_getifaddrs());
	ROW("utime_now", row_utime_now(dir));
	ROW("scandir_unsorted", row_scandir_unsorted(dir));
	ROW("malloc_after_odd_sbrk", row_malloc_after_odd_sbrk());
	ROW("data_limit_with_mmap", row_data_limit_with_mmap());
	ROW("refused_malloc_keeps_break", row_refused_malloc_keeps_break());
	ROW("sbrk_beside_malloc", row_sbrk_beside_malloc());
	ROW("refused_sbrk_beside_malloc", row_refused_sbrk_beside_malloc());
	ROW("data_limit_after_mmap", row_data_limit_after_mmap());
	ROW("strerror_negative", row_strerror_negative());
	ROW("thrd_sleep", row_thrd_sleep());
	ROW("tz_version_1", row_tz_version_1(dir));
	ROW("fork_in_atexit", row_fork_in_atexit());
	ROW("dlopen_now_global", row_dlopen_global(libdir));
	/* #7BW: the host ignores RTLD_NOLOAD/NODELETE; libc sends the wire bit. */
	XROW("dlopen_noload", "#7BW", row_dlopen_noload(libdir));
	ROW("linkat_symlink_follow", row_linkat_follow(dir));
	ROW("lseek_data_hole", row_seek_data_hole(dir));
	ROW("clock_monotonic_boottime", row_clocks());
	ROW("shutdown_shut_wr", row_shutdown_wr());
	ROW("posix_fadvise", row_fadvise(dir));
	ROW("eventfd_nonblock_cloexec", row_eventfd_flags());
	ROW("mknodat_at_fdcwd", row_mknodat_cwd(dir));
	ROW("vfork_exit_exec", row_vfork(argv[0]));
	ROW("vfork_child_state", row_vfork_child_state(dir, argv[0]));
	ROW("vfork_child_pending", row_vfork_child_pending());
	ROW("vfork_nested", row_vfork_nested());
	ROW("vfork_child_death", row_vfork_child_death());
	ROW("cmsg_layout", row_cmsg_layout());
	ROW("scm_rights_stream", row_scm_rights(dir, SOCK_STREAM));
	ROW("scm_rights_dgram", row_scm_rights(dir, SOCK_DGRAM));
	ROW("cmsg_short_and_bad", row_cmsg_short_and_bad());
	ROW("recvmsg_controllen", row_recvmsg_controllen());
	ROW("msghdr_iov", row_msghdr_iov());
	ROW("o_path_dir", row_opath_dir(dir));
	ROW("o_path_file", row_opath_file(dir));
	ROW("o_path_symlink", row_opath_symlink(dir));
	ROW("o_path_fifo", row_opath_fifo(dir));
	ROW("o_path_identity", row_opath_identity(dir, argv[0]));
	ROW("o_path_linkat_empty_path", row_opath_linkat(dir));
	/* #E65: the runtime serves no /proc/self/fd. */
	XROW("o_path_proc_fd", "#E65", row_opath_proc_fd(dir));
	ROW("utimensat_fd_null", row_utimensat_fd_null(dir));
	ROW("at_null_path_efault", row_at_null_path(dir));
	ROW("at_empty_path_self", row_at_empty_path_self(dir));
	XROW("at_empty_path_no_host_route", "#FFB", row_at_empty_path_host(dir));
	printf("# %d failed\n", failures);
	return failures;
}
