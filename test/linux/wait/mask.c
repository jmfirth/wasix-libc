/*
 * firebox#MW3: the waits that install their own signal mask (pselect, ppoll,
 * epoll_pwait, sigsuspend) against Linux, one line per row.
 *
 *     <call>-<case> <outcome>
 *
 * Without arguments: a signal that is already pending when the mask unblocks
 * it, in every shape: a handler with and without SA_RESTART, two signals, a
 * child that has ended, a timeout, a zero timeout, a ready descriptor (and
 * what a second call says with the signal pending again: `next`, and for an
 * epoll entry with EPOLLET or EPOLLONESHOT `edge` and `oneshot`), a closed
 * descriptor, an ignored signal, one the new mask blocks too, one sent to the
 * process while a second thread blocks it. Each row runs in its own
 * process, and WAITS means the call was still waiting after two seconds.
 *
 * `mask storm <call> <rounds> [<timeout ms> [<spread us>]]`: another process
 * sends one signal per round at a random moment around the start of the wait,
 * within <spread> microseconds if given (for a runtime with a widened gap).
 * `hang` counts the rounds whose wait did not end within two seconds of the
 * signal.
 *
 * The oracle is the same source built natively on Alpine abbc135a7d39
 * (`apk add gcc musl-dev; gcc -O1 mask.c -o mask -lpthread`).
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/epoll.h>
#include <sys/mman.h>
#include <sys/select.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

enum { PSELECT, PPOLL, EPOLL, SUSPEND, CALLS };
static const char *const call_name[] = { "pselect", "ppoll", "epoll_pwait", "sigsuspend" };

static int pipe_fds[2], epfd;
static volatile sig_atomic_t ran, to_pipe;

static void handler(int sig)
{
	int e = errno;
	ran++;
	if (to_pipe && write(pipe_fds[1], "x", 1) != 1) _exit(9);
	errno = e;
}

static long long now_ms(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1000LL + t.tv_nsec / 1000000;
}

static void set_up(void)
{
	struct epoll_event ev = { .events = EPOLLIN };
	if (pipe(pipe_fds) || (epfd = epoll_create1(0)) < 0 ||
	    epoll_ctl(epfd, EPOLL_CTL_ADD, pipe_fds[0], &ev)) {
		perror("set_up");
		exit(2);
	}
}

/* ms < 0: without a timeout */
static int wait_with(int call, const sigset_t *mask, int ms)
{
	struct timespec ts = { ms / 1000, ms % 1000 * 1000000L }, *to = ms < 0 ? 0 : &ts;
	switch (call) {
	case PSELECT: {
		fd_set r;
		FD_ZERO(&r);
		FD_SET(pipe_fds[0], &r);
		return pselect(pipe_fds[0] + 1, &r, 0, 0, to, mask);
	}
	case PPOLL: {
		struct pollfd p = { .fd = pipe_fds[0], .events = POLLIN };
		return ppoll(&p, 1, to, mask);
	}
	case EPOLL: {
		struct epoll_event ev;
		return epoll_pwait(epfd, &ev, 1, ms, mask);
	}
	}
	return sigsuspend(mask);
}

static void act(int sig, void (*f)(int), int flags)
{
	struct sigaction sa = { .sa_handler = f, .sa_flags = flags };
	sigaction(sig, &sa, 0);
}

static void block(int sig)
{
	sigset_t s;
	sigemptyset(&s);
	sigaddset(&s, sig);
	sigprocmask(SIG_BLOCK, &s, 0);
}

static int pending(int sig)
{
	sigset_t s;
	sigpending(&s);
	return sigismember(&s, sig);
}

static void *sleeper(void *arg)
{
	atomic_store((atomic_int *)arg, 1);
	for (;;) sleep(1);
}

static const char *const cases[] = {
	"pending", "restart", "two", "child", "timed", "zero", "ready", "next",
	"edge", "oneshot", "selfpipe",
	"ignored", "ignored-ready", "closed", "default", "blocked", "thread", "later", 0
};

static void row(int call, const char *c)
{
	sigset_t mask;
	int ms = -1, sig = SIGUSR1, send = 1;
	pid_t me = getpid();
	set_up();
	sigemptyset(&mask);
	block(SIGUSR1);
	block(SIGUSR2);
	block(SIGCHLD);
	act(SIGUSR1, handler, 0);
	act(SIGUSR2, handler, 0);
	act(SIGCHLD, handler, 0);
	if (!strcmp(c, "restart")) act(SIGUSR1, handler, SA_RESTART);
	if (!strcmp(c, "two")) raise(SIGUSR2);
	if (!strcmp(c, "timed")) ms = 1500;
	if (!strcmp(c, "zero")) ms = 0;
	int again = !strcmp(c, "next") || !strcmp(c, "edge") || !strcmp(c, "oneshot");
	if (again && strcmp(c, "next")) {
		struct epoll_event ev = { .events = EPOLLIN };
		ev.events |= !strcmp(c, "edge") ? EPOLLET : EPOLLONESHOT;
		if (epoll_ctl(epfd, EPOLL_CTL_MOD, pipe_fds[0], &ev)) _exit(9);
	}
	if ((again || !strcmp(c, "ready") || !strcmp(c, "ignored-ready")) && write(pipe_fds[1], "x", 1) != 1) _exit(9);
	if (!strcmp(c, "selfpipe")) to_pipe = 1;
	if (!strcmp(c, "closed")) {
		close(pipe_fds[0]);
		close(epfd);
	}
	if (!strncmp(c, "ignored", 7)) act(SIGUSR1, SIG_IGN, 0);
	if (!strcmp(c, "default")) act(sig = SIGCHLD, SIG_DFL, 0);
	if (!strcmp(c, "blocked")) sigaddset(&mask, SIGUSR1);
	if (!strcmp(c, "child")) {
		sig = SIGCHLD, send = 0;
		if (!fork()) _exit(0);
		while (!pending(SIGCHLD)) usleep(1000);
	}
	if (!strcmp(c, "thread")) {
		static atomic_int up;
		pthread_t t;
		pthread_create(&t, 0, sleeper, &up);
		while (!atomic_load(&up)) usleep(1000);
		kill(me, sig);
		send = 0;
	}
	if (!strcmp(c, "later")) {
		send = 0;
		if (!fork()) {
			usleep(200000);
			kill(me, SIGUSR1);
			_exit(0);
		}
		/* the child's own end must not end the wait */
		sigaddset(&mask, SIGCHLD);
	}
	if (send) raise(sig);
	long long t = now_ms();
	errno = 0;
	int r = wait_with(call, &mask, ms), e = errno;
	t = now_ms() - t;
	if (again) {
		/* the signal is pending again: a wait that lets it win never reports
		 * the descriptor to a program that gets one every round */
		raise(sig);
		int second = wait_with(call, &mask, 1000);
		printf("%s-%s r=%d, then r=%d\n", call_name[call], c, r, second);
		fflush(stdout);
		_exit(0);
	}
	printf("%s-%s r=%d %s ran=%d pending=%d %s\n", call_name[call], c, r,
	       e == EINTR ? "EINTR" : e ? strerror(e) : "-", (int)ran, pending(sig),
	       t < 1000 ? "soon" : "late");
	fflush(stdout);
	_exit(0);
}

static void rows(void)
{
	for (int call = 0; call < CALLS; call++)
		for (int i = 0; cases[i]; i++) {
			const char *c = cases[i];
			if (call == SUSPEND && (!strcmp(c, "timed") || !strcmp(c, "zero") || !strcmp(c, "next") ||
			                        !strcmp(c, "ready") || !strcmp(c, "selfpipe") ||
			                        !strcmp(c, "ignored-ready") || !strcmp(c, "closed")))
				continue;
			if (call != EPOLL && (!strcmp(c, "edge") || !strcmp(c, "oneshot"))) continue;
			pid_t p = fork();
			if (!p) row(call, c);
			long long end = now_ms() + 2000;
			int st;
			pid_t got;
			while (!(got = waitpid(p, &st, WNOHANG)) && now_ms() < end) usleep(5000);
			if (!got) {
				kill(p, SIGKILL);
				waitpid(p, &st, 0);
				printf("%s-%s WAITS\n", call_name[call], c);
				fflush(stdout);
			} else if (st) {
				printf("%s-%s status %#x\n", call_name[call], c, st);
				fflush(stdout);
			}
		}
}

struct shared {
	atomic_int round, ack, hang;
};

static unsigned next(unsigned *x)
{
	*x ^= *x << 13;
	*x ^= *x >> 17;
	*x ^= *x << 5;
	return *x;
}

static void spin(unsigned n)
{
	for (volatile unsigned i = 0; i < n; i++);
}

static void sender(struct shared *s, int rounds, pid_t to, int spread)
{
	unsigned x = 2463534242u;
	for (int n = 1; n <= rounds; n++) {
		while (atomic_load(&s->round) < n) spin(20);
		if (spread) usleep(next(&x) % spread);
		else spin(next(&x) % 4000);
		kill(to, SIGUSR1);
		long long end = 0;
		for (unsigned i = 1; atomic_load(&s->ack) < n; i++) {
			spin(20);
			if (i % 4096) continue;
			if (!end) end = now_ms() + 2000;
			else if (now_ms() > end) {
				atomic_fetch_add(&s->hang, 1);
				kill(to, SIGUSR1);
				end = 0;
			}
		}
	}
	_exit(0);
}

static int storm(int call, int rounds, int ms, int spread)
{
	set_up();
	struct shared *s = mmap(0, sizeof *s, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	if (s == MAP_FAILED) {
		perror("mmap");
		return 2;
	}
	sigset_t none;
	sigemptyset(&none);
	block(SIGUSR1);
	act(SIGUSR1, handler, 0);
	pid_t me = getpid(), p = fork();
	if (!p) sender(s, rounds, me, spread);
	unsigned x = 88675123u;
	int calls = 0, other = 0, for_nothing = 0;
	for (int n = 1; n <= rounds; n++) {
		ran = 0;
		atomic_store(&s->round, n);
		/* A system call in between: a signal that comes before it is already
		 * pending when the wait installs its mask. */
		spin(next(&x) % 4000);
		now_ms();
		spin(next(&x) % 4000);
		while (!ran) {
			int r = wait_with(call, &none, ms);
			calls++;
			if (r != -1 || errno != EINTR) other++;
			else if (!ran) for_nothing++;
		}
		atomic_store(&s->ack, n);
	}
	int st;
	waitpid(p, &st, 0);
	printf("%s rounds=%d calls=%d hang=%d not-eintr=%d eintr-without-handler=%d\n",
	       call_name[call], rounds, calls, atomic_load(&s->hang), other, for_nothing);
	return atomic_load(&s->hang) || other;
}

int main(int argc, char **argv)
{
	if (argc >= 4 && !strcmp(argv[1], "storm"))
		for (int i = 0; i < CALLS; i++)
			if (!strcmp(argv[2], call_name[i]))
				return storm(i, atoi(argv[3]), argc > 4 ? atoi(argv[4]) : -1,
				             argc > 5 ? atoi(argv[5]) : 0);
	if (argc != 1) {
		fprintf(stderr, "usage: mask [storm <call> <rounds> [<timeout ms> [<spread us>]]]\n");
		return 2;
	}
	rows();
	return 0;
}
