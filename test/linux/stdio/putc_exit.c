/* firebox#H38 — a thread's exit must not release a stream lock that another
 * thread holds.
 *
 * Two threads write whole records to one FILE, each under flockfile. A third,
 * a new thread each time, has to wait for the lock in putc and then exits.
 * When putc left the lock on its thread's held-lock list, that exit released
 * the stream under whichever writer was in it: two threads were then inside at
 * once, records came out broken, and the stream was usually left locked for
 * ever.
 *
 *   cc -O1 -pthread putc_exit.c && ./a.out
 *
 * Every record must come out whole and the counts exact. Exits 0 on success, 1
 * on broken output, 2 when stuck: no progress for 15 seconds, or not finished
 * in 60. On Linux: "a 100 b 100 dots 100, broken 0". */
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

enum { N = 100, LEN = 40 };
static FILE *f;
static volatile int na, nb, nd;

static void *writer(void *arg)
{
	int ch = *(char *)arg;
	for (int i = 0; i < N; i++) {
		flockfile(f);
		for (int j = 0; j < LEN; j++) {
			putc_unlocked(ch, f);
			if (j % 8 == 0) sched_yield();
		}
		putc_unlocked('\n', f);
		funlockfile(f);
		if (ch == 'a') na++;
		else nb++;
	}
	return 0;
}

static void *dot(void *arg)
{
	putc('.', f);
	return 0;
}

static void *watch(void *arg)
{
	int last = -1, still = 0;
	for (int s = 0; s < 60 && still < 15; s++) {
		sleep(1);
		int now = na + nb + nd;
		still = now == last ? still + 1 : 0;
		last = now;
	}
	fprintf(stderr, "STUCK: a %d b %d dots %d of %d each\n", na, nb, nd, N);
	_exit(2);
}

int main(void)
{
	pthread_t a, b, w, t;
	int ch, prev = 0, run = 0, broken = 0, ra = 0, rb = 0, rd = 0;

	if (!(f = tmpfile())) return perror("tmpfile"), 1;
	if (pthread_create(&w, 0, watch, 0) || pthread_create(&a, 0, writer, "a")
	    || pthread_create(&b, 0, writer, "b"))
		return perror("pthread_create"), 1;
	for (; nd < N; nd++) {
		if (pthread_create(&t, 0, dot, 0)) return perror("pthread_create"), 1;
		pthread_join(t, 0);
	}
	pthread_join(a, 0);
	pthread_join(b, 0);

	rewind(f);
	while ((ch = getc(f)) != EOF) {
		if (ch == '.') {
			rd++;
			if (run) broken++;
		} else if (ch == '\n') {
			if (run != LEN) broken++;
			else if (prev == 'a') ra++;
			else rb++;
			run = 0;
		} else {
			if (run && ch != prev) broken++;
			prev = ch;
			run++;
		}
	}
	printf("a %d b %d dots %d, broken %d\n", ra, rb, rd, broken);
	return broken || run || ra != N || rb != N || rd != N;
}
