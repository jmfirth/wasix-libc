/*
 * firebox#20G: the wait family against Linux, one line per row.
 *
 *     <row> <outcome>
 *
 * waitpid, wait, wait3, wait4 and waitid with every option (WNOHANG,
 * WUNTRACED/WSTOPPED, WCONTINUED, WNOWAIT, WEXITED, __WALL, __WCLONE,
 * __WNOTHREAD), every idtype (P_PID, P_PGID, P_ALL, P_PIDFD), the siginfo_t
 * fields waitid fills, wait4's rusage, ECHILD and EINTR (with and without
 * SA_RESTART), SIGCHLD SIG_IGN and SA_NOCLDWAIT, a WNOWAIT peek followed by
 * the reap of the same child, and pipe EOF at a child's exit (before it is
 * reaped). Outcomes name no pid: `c` is the child the row made, `other` is
 * any other process, and errors are errno names.
 *
 * The oracle is the same source built natively on Alpine abbc135a7d39
 * (`apk add gcc musl-dev; gcc -O1 wm.c -o wm -lpthread`). Every guard is an
 * alarm: a wait that never returns prints HANG instead of wedging the run.
 *
 * Build (firebox, linux family): clang --target=wasm{32,64}-unknown-linux-muslfirebox
 *     [-static] wm.c -o wm.wasm
 */
#define _GNU_SOURCE
#include <errno.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#ifndef P_PIDFD
#define P_PIDFD 3
#endif
#ifndef __WNOTHREAD
#define __WNOTHREAD 0x20000000
#endif
#ifndef __WALL
#define __WALL 0x40000000
#endif
#ifndef __WCLONE
#define __WCLONE 0x80000000
#endif

static void out(const char *row, const char *fmt, ...)
{
	va_list ap;
	printf("%s ", row);
	va_start(ap, fmt);
	vprintf(fmt, ap);
	va_end(ap);
	putchar('\n');
	fflush(stdout);
}

static const char *en(int e)
{
	static char b[16];
	switch (e) {
	case EINVAL: return "EINVAL";
	case ECHILD: return "ECHILD";
	case EINTR: return "EINTR";
	case ENOSYS: return "ENOSYS";
	case EBADF: return "EBADF";
	case EPERM: return "EPERM";
	case ESRCH: return "ESRCH";
	case EFAULT: return "EFAULT";
	case EACCES: return "EACCES";
	}
	snprintf(b, sizeof b, "E%d", e);
	return b;
}

/* ---- hang guard ------------------------------------------------------- */
static volatile sig_atomic_t alarms;
static void on_alarm(int s) { (void)s; alarms++; }
static void guard(int secs)
{
	struct sigaction sa;
	memset(&sa, 0, sizeof sa);
	sa.sa_handler = on_alarm;
	sigaction(SIGALRM, &sa, 0);
	alarms = 0;
	alarm(secs);
}
static void unguard(void) { alarm(0); }
/* A wait that the guard interrupted HUNG: say so instead of EINTR. */
static const char *ge(int e) { return (e == EINTR && alarms) ? "HANG" : en(e); }

/* ---- children --------------------------------------------------------- */
enum { K_EXIT, K_PAUSE, K_STOP, K_ABORT, K_SLEEPEXIT, K_BURN };
static pid_t kids[64];
static int nkids;

static pid_t kid(int mode, int code, int ms)
{
	pid_t p = fork();
	if (p < 0) {
		printf("fork-failed %s\n", en(errno));
		exit(2);
	}
	if (p == 0) {
		signal(SIGALRM, SIG_DFL);
		switch (mode) {
		case K_EXIT: _exit(code);
		case K_PAUSE: for (;;) pause();
		case K_STOP: raise(SIGSTOP); for (;;) pause();
		case K_ABORT: {
			struct rlimit rl = { 0, 0 };
			setrlimit(RLIMIT_CORE, &rl);
			abort();
		}
		case K_SLEEPEXIT: usleep(ms * 1000); _exit(code);
		case K_BURN: {
			struct timespec a, b;
			volatile unsigned long n = 0;
			clock_gettime(CLOCK_MONOTONIC, &a);
			do {
				for (int i = 0; i < 100000; i++) n += i;
				clock_gettime(CLOCK_MONOTONIC, &b);
			} while ((b.tv_sec - a.tv_sec) * 1000 + (b.tv_nsec - a.tv_nsec) / 1000000 < ms);
			_exit(code);
		}
		}
		_exit(99);
	}
	if (nkids < 64) kids[nkids++] = p;
	return p;
}

/* Kill and reap every child a row left behind, so rows do not interact. */
static void reap_all(void)
{
	for (int i = 0; i < nkids; i++) kill(kids[i], SIGKILL);
	for (int i = 0; i < nkids; i++) {
		guard(5);
		while (waitpid(kids[i], 0, 0) < 0 && errno == EINTR && !alarms) {}
		unguard();
	}
	nkids = 0;
	signal(SIGCHLD, SIG_DFL);
	signal(SIGALRM, SIG_DFL);
}

/* Block until child c has exited, without reaping it. A WNOWAIT peek where
 * the libc has one; else a bounded sleep. Returns nothing: the rows that use
 * it judge the state they find. */
static void settle_exit(pid_t c)
{
	siginfo_t si;
	guard(5);
	int r = waitid(P_PID, c, &si, WEXITED | WNOWAIT);
	unguard();
	if (r < 0) usleep(500 * 1000);
}

static const char *who(pid_t r, pid_t c)
{
	return r == c ? "c" : "other";
}

static void st_out(const char *row, pid_t r, int e, int st, pid_t c)
{
	if (r < 0) { out(row, "%s", ge(e)); return; }
	if (r == 0) { out(row, "r=0"); return; }
	if (WIFEXITED(st)) out(row, "r=%s exited=%d", who(r, c), WEXITSTATUS(st));
	else if (WIFSIGNALED(st)) out(row, "r=%s signaled=%d core=%d", who(r, c), WTERMSIG(st), WCOREDUMP(st) ? 1 : 0);
	else if (WIFSTOPPED(st)) out(row, "r=%s stopped=%d", who(r, c), WSTOPSIG(st));
	else if (WIFCONTINUED(st)) out(row, "r=%s continued", who(r, c));
	else out(row, "r=%s raw=%#x", who(r, c), st);
}

static const char *code_name(int code)
{
	static char b[16];
	switch (code) {
	case 0: return "0";
	case CLD_EXITED: return "CLD_EXITED";
	case CLD_KILLED: return "CLD_KILLED";
	case CLD_DUMPED: return "CLD_DUMPED";
	case CLD_TRAPPED: return "CLD_TRAPPED";
	case CLD_STOPPED: return "CLD_STOPPED";
	case CLD_CONTINUED: return "CLD_CONTINUED";
	}
	snprintf(b, sizeof b, "%d", code);
	return b;
}

static void si_out(const char *row, int r, int e, const siginfo_t *si, pid_t c)
{
	if (r < 0) { out(row, "%s", ge(e)); return; }
	const char *sp = si->si_pid == 0 ? "0" : who(si->si_pid, c);
	const char *signo = si->si_signo == SIGCHLD ? "SIGCHLD" : si->si_signo == 0 ? "0" : "other";
	if (si->si_pid == 0)
		out(row, "r=%d signo=%s code=%s pid=0 status=%d", r, signo, code_name(si->si_code), si->si_status);
	else
		out(row, "r=%d signo=%s code=%s pid=%s uid=%s status=%d", r, signo, code_name(si->si_code), sp,
		    si->si_uid == getuid() ? "ok" : "bad", si->si_status);
}

/* waitid with the siginfo_t poisoned first, so a field left unwritten shows. */
static int wid(idtype_t t, id_t id, siginfo_t *si, int opt, int *e)
{
	memset(si, 0x5a, sizeof *si);
	guard(5);
	errno = 0;
	int r = waitid(t, id, si, opt);
	*e = errno;
	unguard();
	return r;
}

static pid_t wp(pid_t p, int *st, int opt, int *e)
{
	*st = 0x5a5a;
	guard(5);
	errno = 0;
	pid_t r = waitpid(p, st, opt);
	*e = errno;
	unguard();
	return r;
}

/* ---- rows ------------------------------------------------------------- */
static void rows_waitpid(void)
{
	int st, e;
	pid_t c, r;

	c = kid(K_EXIT, 7, 0);
	r = wp(c, &st, 0, &e); st_out("wp.exit", r, e, st, c);
	c = kid(K_EXIT, 1, 0);
	guard(5); errno = 0; r = waitpid(c, 0, 0); e = errno; unguard();
	out("wp.null_status", r < 0 ? ge(e) : r == c ? "r=c" : "r=other");
	c = kid(K_PAUSE, 0, 0);
	kill(c, SIGTERM);
	r = wp(c, &st, 0, &e); st_out("wp.killed", r, e, st, c);
	c = kid(K_ABORT, 0, 0);
	r = wp(c, &st, 0, &e); st_out("wp.abort", r, e, st, c);
	c = kid(K_EXIT, 2, 0);
	r = wp(-1, &st, 0, &e); st_out("wp.any", r, e, st, c);
	c = kid(K_EXIT, 3, 0);
	r = wp(c, &st, __WALL, &e); st_out("wp.wall", r, e, st, c);
	c = kid(K_EXIT, 3, 0);
	r = wp(c, &st, __WNOTHREAD, &e); st_out("wp.wnothread", r, e, st, c);
	c = kid(K_EXIT, 3, 0);
	settle_exit(c);
	r = wp(c, &st, __WCLONE | WNOHANG, &e); st_out("wp.wclone", r, e, st, c);
	r = wp(c, &st, 0, &e); st_out("wp.wclone_then_reap", r, e, st, c);
	reap_all();

	c = kid(K_PAUSE, 0, 0);
	r = wp(c, &st, WNOHANG, &e); st_out("wp.wnohang_running", r, e, st, c);
	r = wp(-1, &st, WNOHANG, &e); st_out("wp.wnohang_any_running", r, e, st, c);
	reap_all();
	c = kid(K_EXIT, 4, 0);
	settle_exit(c);
	r = wp(c, &st, WNOHANG, &e); st_out("wp.wnohang_exited", r, e, st, c);
	reap_all();

	r = wp(-1, &st, 0, &e); st_out("wp.echild_none", r, e, st, 0);
	r = wp(-1, &st, WNOHANG, &e); st_out("wp.echild_none_wnohang", r, e, st, 0);
	r = wp(getpid(), &st, 0, &e); st_out("wp.echild_self", r, e, st, 0);

	c = kid(K_EXIT, 5, 0);
	settle_exit(c);
	r = wp(c, &st, WNOWAIT, &e); st_out("wp.wnowait", r, e, st, c);
	r = wp(c, &st, WNOHANG, &e); st_out("wp.wnowait_then_reap", r, e, st, c);
	c = kid(K_EXIT, 5, 0);
	settle_exit(c);
	r = wp(c, &st, 0x100, &e); st_out("wp.badopt", r, e, st, c);
	r = wp(c, &st, WNOHANG, &e); st_out("wp.badopt_then_reap", r, e, st, c);
	reap_all();
}

static void rows_stop(void)
{
	int st, e;
	pid_t c, r;

	c = kid(K_STOP, 0, 0);
	r = wp(c, &st, WUNTRACED, &e); st_out("wp.stop", r, e, st, c);
	r = wp(c, &st, WUNTRACED | WNOHANG, &e); st_out("wp.stop_again", r, e, st, c);
	r = wp(c, &st, WNOHANG, &e); st_out("wp.stopped_exited_only", r, e, st, c);
	kill(c, SIGCONT);
	r = wp(c, &st, WCONTINUED, &e); st_out("wp.cont", r, e, st, c);
	r = wp(c, &st, WCONTINUED | WNOHANG, &e); st_out("wp.cont_again", r, e, st, c);
	kill(c, SIGSTOP);
	r = wp(c, &st, WUNTRACED, &e); st_out("wp.restop", r, e, st, c);
	kill(c, SIGKILL);
	r = wp(c, &st, 0, &e); st_out("wp.stop_kill", r, e, st, c);
	reap_all();

	c = kid(K_STOP, 0, 0);
	r = wp(-1, &st, WUNTRACED, &e); st_out("wp.stop_any", r, e, st, c);
	kill(c, SIGCONT);
	r = wp(-1, &st, WCONTINUED, &e); st_out("wp.cont_any", r, e, st, c);
	reap_all();

	/* a stop found by polling, any-child */
	c = kid(K_STOP, 0, 0);
	r = 0;
	for (int i = 0; i < 300 && r == 0; i++) {
		r = wp(-1, &st, WUNTRACED | WNOHANG, &e);
		if (r == 0) usleep(10 * 1000);
	}
	st_out("wp.stop_any_wnohang", r, e, st, c);
	kill(c, SIGCONT);
	r = 0;
	for (int i = 0; i < 300 && r == 0; i++) {
		r = wp(c, &st, WCONTINUED | WNOHANG, &e);
		if (r == 0) usleep(10 * 1000);
	}
	st_out("wp.cont_wnohang", r, e, st, c);
	reap_all();
}

static void rows_pgid(void)
{
	int st, e;
	pid_t a, b, c, r;
	siginfo_t si;

	/* A leads its own group and stays alive; B joins A's group and exits. A
	 * wait for the group must report B, not wait for the process numbered A. */
	a = kid(K_PAUSE, 0, 0);
	setpgid(a, a);
	b = fork();
	if (b == 0) { setpgid(0, a); usleep(100 * 1000); _exit(4); }
	kids[nkids++] = b;
	setpgid(b, a);
	r = wp(-a, &st, 0, &e); st_out("wp.pgid_neg", r, e, st, b);
	b = fork();
	if (b == 0) { setpgid(0, a); usleep(100 * 1000); _exit(5); }
	kids[nkids++] = b;
	setpgid(b, a);
	r = wid(P_PGID, a, &si, WEXITED, &e); si_out("wi.pgid", r, e, &si, b);
	r = wp(-a, &st, WNOHANG, &e); st_out("wp.pgid_neg_running", r, e, st, a);
	kill(a, SIGKILL);
	r = wp(-a, &st, 0, &e); st_out("wp.pgid_neg_leader", r, e, st, a);
	r = wp(-a, &st, WNOHANG, &e); st_out("wp.pgid_neg_echild", r, e, st, a);
	reap_all();

	c = kid(K_EXIT, 5, 0);
	r = wp(0, &st, 0, &e); st_out("wp.pgid0", r, e, st, c);
	c = kid(K_EXIT, 6, 0);
	r = wid(P_PGID, 0, &si, WEXITED, &e); si_out("wi.pgid0", r, e, &si, c);
	/* a child in another group is no member of ours */
	c = kid(K_PAUSE, 0, 0);
	setpgid(c, c);
	r = wp(0, &st, WNOHANG, &e); st_out("wp.pgid0_other_group", r, e, st, c);
	r = wid(P_PGID, 0, &si, WEXITED | WNOHANG, &e); si_out("wi.pgid0_other_group", r, e, &si, c);
	r = wp(-1, &st, WNOHANG, &e); st_out("wp.any_sees_other_group", r, e, st, c);
	reap_all();
}

static void rows_wait4(void)
{
	int st, e;
	pid_t c, r;
	struct rusage ru;

	c = kid(K_BURN, 0, 300);
	memset(&ru, 0x5a, sizeof ru);
	guard(10); errno = 0; r = wait4(c, &st, 0, &ru); e = errno; unguard();
	if (r < 0) out("w4.rusage", "%s", ge(e));
	else {
		long us = ru.ru_utime.tv_sec * 1000000L + ru.ru_utime.tv_usec + ru.ru_stime.tv_sec * 1000000L + ru.ru_stime.tv_usec;
		out("w4.rusage", "r=%s exited=%d cpu=%s rss=%s", who(r, c), WEXITSTATUS(st),
		    us >= 100000 ? ">=100ms" : us > 0 ? "<100ms" : "0", ru.ru_maxrss > 0 ? "yes" : "0");
	}
	c = kid(K_PAUSE, 0, 0);
	memset(&ru, 0x5a, sizeof ru);
	errno = 0; r = wait4(c, &st, WNOHANG, &ru); e = errno;
	if (r < 0) out("w4.wnohang_running", "%s", en(e));
	else out("w4.wnohang_running", "r=%d ru_zero=%s", r, ru.ru_utime.tv_sec == 0 && ru.ru_utime.tv_usec == 0 && ru.ru_maxrss == 0 ? "yes" : "no");
	reap_all();
	c = kid(K_EXIT, 1, 0);
	settle_exit(c);
	errno = 0; r = wait4(c, &st, WNOWAIT, &ru); e = errno;
	st_out("w4.wnowait", r, e, st, c);
	errno = 0; r = wait4(c, &st, 0, 0); e = errno;
	st_out("w4.wnowait_then_reap", r, e, st, c);
	errno = 0; r = wait4(-1, &st, 0, &ru); e = errno;
	st_out("w4.echild", r, e, st, 0);
	c = kid(K_EXIT, 2, 0);
	guard(5); errno = 0; r = wait3(&st, 0, &ru); e = errno; unguard();
	st_out("w3.basic", r, e, st, c);
	c = kid(K_EXIT, 3, 0);
	guard(5); errno = 0; r = wait(&st); e = errno; unguard();
	st_out("wait.basic", r, e, st, c);
	reap_all();
}

static void rows_waitid(void)
{
	int st, e, r;
	pid_t c;
	siginfo_t si;

	c = kid(K_EXIT, 7, 0);
	r = wid(P_PID, c, &si, WEXITED, &e); si_out("wi.exit", r, e, &si, c);
	c = kid(K_PAUSE, 0, 0);
	kill(c, SIGTERM);
	r = wid(P_PID, c, &si, WEXITED, &e); si_out("wi.killed", r, e, &si, c);
	c = kid(K_ABORT, 0, 0);
	r = wid(P_PID, c, &si, WEXITED, &e); si_out("wi.abort", r, e, &si, c);
	c = kid(K_EXIT, 8, 0);
	r = wid(P_ALL, 0, &si, WEXITED, &e); si_out("wi.all", r, e, &si, c);
	c = kid(K_EXIT, 8, 0);
	guard(5); errno = 0; r = waitid(P_PID, c, 0, WEXITED); e = errno; unguard();
	out("wi.null_info", r < 0 ? ge(e) : "r=0");
	r = wp(c, &st, WNOHANG, &e); st_out("wi.null_info_reaped", r, e, st, c);
	c = kid(K_EXIT, 3, 0);
	r = wid(P_PID, c, &si, WEXITED | __WALL, &e); si_out("wi.wall", r, e, &si, c);
	c = kid(K_EXIT, 3, 0);
	settle_exit(c);
	r = wid(P_PID, c, &si, WEXITED | __WCLONE | WNOHANG, &e); si_out("wi.wclone", r, e, &si, c);
	reap_all();

	c = kid(K_PAUSE, 0, 0);
	r = wid(P_PID, c, &si, WEXITED | WNOHANG, &e); si_out("wi.wnohang_running", r, e, &si, c);
	r = wid(P_ALL, 0, &si, WEXITED | WNOHANG, &e); si_out("wi.wnohang_all_running", r, e, &si, c);
	r = wid(P_PID, c, &si, WEXITED | WNOWAIT | WNOHANG, &e); si_out("wi.nowait_wnohang_running", r, e, &si, c);
	reap_all();

	/* the peek: report, leave waitable, then the reap returns the same child */
	c = kid(K_EXIT, 9, 0);
	r = wid(P_PID, c, &si, WEXITED | WNOWAIT, &e); si_out("wi.nowait", r, e, &si, c);
	r = wid(P_PID, c, &si, WEXITED | WNOWAIT, &e); si_out("wi.nowait_again", r, e, &si, c);
	errno = 0;
	out("wi.nowait_zombie_kill0", kill(c, 0) == 0 ? "ok" : en(errno));
	r = wid(P_ALL, 0, &si, WEXITED | WNOWAIT | WNOHANG, &e); si_out("wi.nowait_all_wnohang", r, e, &si, c);
	r = wp(c, &st, 0, &e); st_out("wi.nowait_then_waitpid", r, e, st, c);
	r = wid(P_PID, c, &si, WEXITED | WNOHANG, &e); si_out("wi.nowait_reaped", r, e, &si, c);
	c = kid(K_SLEEPEXIT, 10, 200);
	r = wid(P_PID, c, &si, WEXITED | WNOWAIT, &e); si_out("wi.nowait_blocking", r, e, &si, c);
	r = wid(P_PID, c, &si, WEXITED, &e); si_out("wi.nowait_then_waitid", r, e, &si, c);
	c = kid(K_SLEEPEXIT, 11, 100);
	r = wid(P_ALL, 0, &si, WEXITED | WNOWAIT, &e); si_out("wi.nowait_all", r, e, &si, c);
	r = wid(P_ALL, 0, &si, WEXITED, &e); si_out("wi.nowait_all_then_reap", r, e, &si, c);
	c = kid(K_PAUSE, 0, 0);
	kill(c, SIGKILL);
	r = wid(P_PID, c, &si, WEXITED | WNOWAIT, &e); si_out("wi.nowait_killed", r, e, &si, c);
	r = wp(c, &st, 0, &e); st_out("wi.nowait_killed_then_waitpid", r, e, st, c);
	reap_all();

	/* stops and continues */
	c = kid(K_STOP, 0, 0);
	r = wid(P_PID, c, &si, WSTOPPED | WNOWAIT, &e); si_out("wi.stopped_nowait", r, e, &si, c);
	r = wid(P_PID, c, &si, WSTOPPED | WNOWAIT, &e); si_out("wi.stopped_nowait_again", r, e, &si, c);
	r = wid(P_PID, c, &si, WSTOPPED, &e); si_out("wi.stopped", r, e, &si, c);
	r = wid(P_PID, c, &si, WSTOPPED | WNOHANG, &e); si_out("wi.stopped_consumed", r, e, &si, c);
	r = wid(P_PID, c, &si, WEXITED | WNOHANG, &e); si_out("wi.exited_ignores_stop", r, e, &si, c);
	kill(c, SIGCONT);
	r = wid(P_PID, c, &si, WCONTINUED | WNOWAIT, &e); si_out("wi.continued_nowait", r, e, &si, c);
	r = wid(P_PID, c, &si, WCONTINUED, &e); si_out("wi.continued", r, e, &si, c);
	r = wid(P_PID, c, &si, WCONTINUED | WNOHANG, &e); si_out("wi.continued_consumed", r, e, &si, c);
	kill(c, SIGSTOP);
	r = wid(P_PID, c, &si, WSTOPPED | WNOWAIT, &e); si_out("wi.restop_nowait", r, e, &si, c);
	r = wp(c, &st, WUNTRACED, &e); st_out("wi.restop_nowait_then_waitpid", r, e, st, c);
	kill(c, SIGCONT);
	r = wid(P_PID, c, &si, WCONTINUED | WNOWAIT, &e); si_out("wi.recont_nowait", r, e, &si, c);
	r = wp(c, &st, WCONTINUED, &e); st_out("wi.recont_nowait_then_waitpid", r, e, st, c);
	kill(c, SIGSTOP);
	r = wid(P_PID, c, &si, WSTOPPED | WNOWAIT, &e); /* wait for the stop to land */
	kill(c, SIGKILL);
	r = wid(P_PID, c, &si, WEXITED | WSTOPPED, &e); si_out("wi.killed_while_stopped", r, e, &si, c);
	reap_all();
	c = kid(K_STOP, 0, 0);
	r = wid(P_ALL, 0, &si, WSTOPPED, &e); si_out("wi.stopped_all", r, e, &si, c);
	kill(c, SIGCONT);
	r = wid(P_ALL, 0, &si, WCONTINUED, &e); si_out("wi.continued_all", r, e, &si, c);
	reap_all();
	c = kid(K_EXIT, 0, 0);
	settle_exit(c);
	r = wid(P_PID, c, &si, WSTOPPED | WCONTINUED | WNOHANG, &e); si_out("wi.stopped_ignores_exit", r, e, &si, c);
	reap_all();

	/* refusals */
	c = kid(K_PAUSE, 0, 0);
	r = wid(P_ALL, 0, &si, 0, &e); si_out("wi.einval_noopts", r, e, &si, c);
	r = wid(P_ALL, 0, &si, WNOHANG, &e); si_out("wi.einval_wnohang_only", r, e, &si, c);
	r = wid(P_ALL, 0, &si, WEXITED | 0x100, &e); si_out("wi.einval_badopt", r, e, &si, c);
	r = wid((idtype_t)42, 0, &si, WEXITED, &e); si_out("wi.einval_idtype", r, e, &si, c);
	r = wid(P_PID, 0, &si, WEXITED, &e); si_out("wi.einval_pid0", r, e, &si, c);
	reap_all();
	r = wid(P_ALL, 0, &si, WEXITED, &e); si_out("wi.echild_all", r, e, &si, 0);
	r = wid(P_PID, getpid(), &si, WEXITED, &e); si_out("wi.echild_pid", r, e, &si, 0);

	/* P_PIDFD */
	c = kid(K_EXIT, 2, 0);
	int fd = -1;
#ifdef SYS_pidfd_open
	errno = 0;
	fd = syscall(SYS_pidfd_open, c, 0);
	e = errno;
#else
	e = ENOSYS;
#endif
	out("pidfd_open", fd >= 0 ? "ok" : en(e));
	if (fd >= 0) {
		r = wid(P_PIDFD, fd, &si, WEXITED, &e); si_out("wi.pidfd", r, e, &si, c);
		close(fd);
	}
	r = wid(P_PIDFD, 0, &si, WEXITED | WNOHANG, &e); si_out("wi.pidfd_not_a_pidfd", r, e, &si, c);
	r = wid(P_PIDFD, (id_t)-1, &si, WEXITED | WNOHANG, &e); si_out("wi.pidfd_negative", r, e, &si, c);
	reap_all();
}

static volatile sig_atomic_t hits;
static void on_hit(int s) { (void)s; hits++; }
static void arm(int restart, int ms)
{
	struct sigaction sa;
	memset(&sa, 0, sizeof sa);
	sa.sa_handler = on_hit;
	sa.sa_flags = restart ? SA_RESTART : 0;
	sigaction(SIGALRM, &sa, 0);
	hits = 0;
	struct itimerval it = { { 0, 0 }, { 0, ms * 1000 } };
	setitimer(ITIMER_REAL, &it, 0);
}

static void rows_eintr(void)
{
	int st, e, r;
	pid_t c;
	siginfo_t si;

	c = kid(K_PAUSE, 0, 0);
	arm(0, 300);
	errno = 0; r = waitpid(c, &st, 0); e = errno;
	out("intr.waitpid", "%s handler=%d", r < 0 ? en(e) : "returned", (int)hits);
	arm(0, 300);
	errno = 0; r = waitid(P_PID, c, &si, WEXITED); e = errno;
	out("intr.waitid", "%s handler=%d", r < 0 ? en(e) : "returned", (int)hits);
	arm(0, 300);
	errno = 0; r = waitid(P_PID, c, &si, WEXITED | WNOWAIT); e = errno;
	out("intr.waitid_nowait", "%s handler=%d", r < 0 ? en(e) : "returned", (int)hits);
	arm(0, 300);
	errno = 0; r = wait4(c, &st, 0, 0); e = errno;
	out("intr.wait4", "%s handler=%d", r < 0 ? en(e) : "returned", (int)hits);
	reap_all();

	c = kid(K_SLEEPEXIT, 4, 1000);
	arm(1, 300);
	errno = 0; r = waitpid(c, &st, 0); e = errno;
	if (r < 0) out("intr.waitpid_restart", "%s handler=%d", en(e), (int)hits);
	else out("intr.waitpid_restart", "r=%s exited=%d handler=%d", who(r, c), WEXITSTATUS(st), (int)hits);
	c = kid(K_SLEEPEXIT, 5, 1000);
	arm(1, 300);
	memset(&si, 0, sizeof si);
	errno = 0; r = waitid(P_PID, c, &si, WEXITED); e = errno;
	if (r < 0) out("intr.waitid_restart", "%s handler=%d", en(e), (int)hits);
	else out("intr.waitid_restart", "pid=%s status=%d handler=%d", who(si.si_pid, c), si.si_status, (int)hits);
	c = kid(K_SLEEPEXIT, 6, 1000);
	arm(1, 300);
	memset(&si, 0, sizeof si);
	errno = 0; r = waitid(P_PID, c, &si, WEXITED | WNOWAIT); e = errno;
	if (r < 0) out("intr.waitid_nowait_restart", "%s handler=%d", en(e), (int)hits);
	else out("intr.waitid_nowait_restart", "pid=%s status=%d handler=%d", who(si.si_pid, c), si.si_status, (int)hits);
	reap_all();
}

static volatile sig_atomic_t chlds;
static void on_chld(int s) { (void)s; chlds++; }

static void rows_autoreap(void)
{
	int st, e, r;
	pid_t c;
	siginfo_t si;

	signal(SIGCHLD, SIG_IGN);
	c = kid(K_SLEEPEXIT, 0, 100);
	r = wp(c, &st, 0, &e); st_out("ign.waitpid", r, e, st, c);
	c = kid(K_SLEEPEXIT, 0, 100);
	r = wp(-1, &st, 0, &e); st_out("ign.waitpid_any", r, e, st, c);
	c = kid(K_EXIT, 0, 0);
	usleep(300 * 1000);
	r = wp(-1, &st, WNOHANG, &e); st_out("ign.wnohang_after_exit", r, e, st, c);
	c = kid(K_SLEEPEXIT, 0, 100);
	r = wid(P_ALL, 0, &si, WEXITED, &e); si_out("ign.waitid", r, e, &si, c);
	c = kid(K_SLEEPEXIT, 0, 100);
	r = wid(P_PID, c, &si, WEXITED | WNOWAIT, &e); si_out("ign.waitid_nowait", r, e, &si, c);
	c = kid(K_STOP, 0, 0);
	r = wp(c, &st, WUNTRACED, &e); st_out("ign.stop_reported", r, e, st, c);
	kill(c, SIGKILL);
	r = wp(c, &st, 0, &e); st_out("ign.stop_then_killed", r, e, st, c);
	reap_all();

	struct sigaction sa;
	memset(&sa, 0, sizeof sa);
	sa.sa_handler = on_chld;
	sa.sa_flags = SA_NOCLDWAIT;
	sigaction(SIGCHLD, &sa, 0);
	chlds = 0;
	c = kid(K_SLEEPEXIT, 0, 100);
	r = wp(-1, &st, 0, &e);
	usleep(100 * 1000);
	if (r < 0) out("nocldwait.waitpid", "%s handler=%s", ge(e), chlds ? "yes" : "no");
	else st_out("nocldwait.waitpid", r, e, st, c);
	c = kid(K_EXIT, 0, 0);
	usleep(300 * 1000);
	r = wid(P_ALL, 0, &si, WEXITED | WNOHANG, &e); si_out("nocldwait.waitid_after_exit", r, e, &si, c);
	reap_all();
}

/* Linux closes a process's descriptors when it exits, before its parent reaps
 * it: a reader sees EOF while the child is still a zombie. */
static void rows_eof(void)
{
	int p[2], st, e;
	pid_t c, r;
	char ch = 0;

	if (pipe(p)) { out("eof.before_reap", "pipe %s", en(errno)); return; }
	c = fork();
	if (c == 0) { close(p[0]); write(p[1], "x", 1); _exit(0); }
	kids[nkids++] = c;
	close(p[1]);
	settle_exit(c);
	struct pollfd pf = { p[0], POLLIN, 0 };
	int n1 = poll(&pf, 1, 2000) == 1 ? (int)read(p[0], &ch, 1) : -2;
	int n2 = poll(&pf, 1, 2000) == 1 ? (int)read(p[0], &ch, 1) : -2;
	out("eof.before_reap", "first=%d second=%s", n1, n2 == 0 ? "eof" : n2 == -2 ? "timeout" : "data");
	close(p[0]);
	r = wp(c, &st, 0, &e); st_out("eof.then_reap", r, e, st, c);
	reap_all();
}

static pid_t thr_child;
static void *thr_wait(void *arg)
{
	int st = 0;
	pid_t r = waitpid(thr_child, &st, 0);
	*(int *)arg = (r == thr_child && WIFEXITED(st)) ? WEXITSTATUS(st) : -1000 - errno;
	return 0;
}

static void rows_thread(void)
{
	pthread_t t;
	int res = -1;
	thr_child = kid(K_SLEEPEXIT, 3, 100);
	guard(10);
	if (pthread_create(&t, 0, thr_wait, &res)) { out("thr.waitpid_sibling_thread", "pthread_create failed"); return; }
	pthread_join(t, 0);
	unguard();
	if (res >= 0) out("thr.waitpid_sibling_thread", "exited=%d", res);
	else out("thr.waitpid_sibling_thread", "%s", en(-1000 - res));
	reap_all();
}

int main(int argc, char **argv)
{
	const char *only = argc > 1 ? argv[1] : "";
	setvbuf(stdout, 0, _IOLBF, 0);
#define RUN(n, f) if (!*only || !strcmp(only, n)) f()
	RUN("waitpid", rows_waitpid);
	RUN("stop", rows_stop);
	RUN("pgid", rows_pgid);
	RUN("wait4", rows_wait4);
	RUN("waitid", rows_waitid);
	RUN("eintr", rows_eintr);
	RUN("autoreap", rows_autoreap);
	RUN("eof", rows_eof);
	RUN("thread", rows_thread);
	out("done", "ok");
	return 0;
}
