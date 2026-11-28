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
#include <arpa/inet.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <netdb.h>
#include <netinet/in.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <signal.h>
#include <string.h>
#include <sys/eventfd.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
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

static void on_alarm(int sig) { (void)sig; }

int main(int argc, char **argv)
{
	if (argc > 1 && !strcmp(argv[1], "--vfork-child")) return 9;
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
	ROW("getifaddrs_sa_family", row_getifaddrs());
	ROW("utime_now", row_utime_now(dir));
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
	printf("# %d failed\n", failures);
	return failures;
}
