/* firebox#RBJ — the initial thread must not walk into a stream that another
 * thread's putc or getc holds.
 *
 * An uncontended putc locks the stream without saying who holds it. The value
 * it stored was the initial thread's own tid, so that thread took the stream
 * for its own and wrote to it unlocked.
 *
 * Row 1: a thread is inside putc, blocked on a full pipe; nobody else may take
 * the lock. Row 2: the same inside getc, on an empty pipe. Row 3: the initial
 * thread and another each putc N bytes to one file; none is lost or doubled.
 *
 *   cc -O1 -pthread putc_main.c && ./a.out
 *
 * One line per row, `ok` or `not ok`; exits with the number of failed rows.
 * Linux passes every row. */
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

enum { N = 20000 };
static int failed;

static void row(const char *what, int ok)
{
	printf("%s %s\n", ok ? "ok" : "not ok", what);
	fflush(stdout);
	failed += !ok;
}

static void *put1(void *f) { putc('w', f); return 0; }
static void *get1(void *f) { getc(f); return 0; }
static void *put(void *f) { for (int i = 0; i < N; i++) putc('a', f); return 0; }

static void *try(void *f)
{
	if (ftrylockfile(f)) return 0;
	funlockfile(f);
	return f;
}

/* May this thread, or another, take f's lock while `fn` is inside it? */
static void held(const char *what, FILE *f, void *(*fn)(void *), pthread_t *t)
{
	pthread_t u;
	void *other;
	setvbuf(f, 0, _IONBF, 0);
	pthread_create(t, 0, fn, f);
	usleep(300000);
	pthread_create(&u, 0, try, f);
	pthread_join(u, &other);
	row(what, !other && !try(f));
}

int main(void)
{
	pthread_t t;
	int p[2], q[2], ch, a = 0, b = 0, o = 0;
	char buf[4096];

	alarm(60);
	if (pipe(p) || pipe(q)) return perror("pipe"), 1;
	memset(buf, 'x', sizeof buf);
	fcntl(p[1], F_SETFL, O_NONBLOCK);
	while (write(p[1], buf, sizeof buf) > 0);
	while (write(p[1], buf, 1) > 0);
	fcntl(p[1], F_SETFL, 0);
	held("a stream held by a thread's putc", fdopen(p[1], "w"), put1, &t);
	if (read(p[0], buf, sizeof buf) > 0) pthread_join(t, 0);
	held("a stream held by a thread's getc", fdopen(q[0], "r"), get1, &t);
	if (write(q[1], buf, 1) == 1) pthread_join(t, 0);

	FILE *f = tmpfile();
	if (!f) return perror("tmpfile"), 1;
	pthread_create(&t, 0, put, f);
	for (int i = 0; i < N; i++) putc('b', f);
	pthread_join(t, 0);
	rewind(f);
	while ((ch = getc(f)) != EOF) *(ch == 'a' ? &a : ch == 'b' ? &b : &o) += 1;
	printf("# a %d b %d other %d, of %d each\n", a, b, o, N);
	row("the initial thread and another write one file", a == N && b == N && !o);
	return failed;
}
