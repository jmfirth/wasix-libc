/* firebox#RBJ — robust mutexes with the initial thread as an owner.
 *
 * musl marks a mutex "not recoverable" with an owner value no Linux tid has,
 * 0x3fffffff. Here that was the initial thread's own tid, so a robust mutex it
 * simply held looked not recoverable to every other thread.
 *
 *   cc -O1 -pthread robust_main.c && ./a.out
 *
 * One line per row, `ok` or `not ok`; exits with the number of failed rows.
 * Linux passes every row. */
#define _GNU_SOURCE
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static pthread_mutex_t m;
static int failed;

static void row(const char *type, const char *what, int got, int want)
{
	printf("%s %s %s: %d", got == want ? "ok" : "not ok", type, what, got);
	if (got != want) failed++, printf(", want %d (%s)", want, strerror(want));
	putchar('\n');
}

static void *try(void *arg)
{
	int r = pthread_mutex_trylock(&m);
	if (!r) pthread_mutex_unlock(&m);
	return (void *)(long)r;
}

static void *lock(void *arg)
{
	struct timespec ts;
	clock_gettime(CLOCK_REALTIME, &ts);
	ts.tv_sec += 10;
	int r = pthread_mutex_timedlock(&m, &ts);
	if (!r) pthread_mutex_unlock(&m);
	return (void *)(long)r;
}

static void *die(void *arg) { return (void *)(long)pthread_mutex_lock(&m); }

static int in_thread(void *(*fn)(void *))
{
	pthread_t t;
	void *r;
	if (pthread_create(&t, 0, fn, 0)) return -1;
	pthread_join(t, &r);
	return (int)(long)r;
}

static void rows(const char *name, int type, int pshared)
{
	pthread_mutexattr_t a;
	pthread_t t;
	void *r;

	pthread_mutexattr_init(&a);
	pthread_mutexattr_settype(&a, type);
	pthread_mutexattr_setpshared(&a, pshared);
	pthread_mutexattr_setrobust(&a, PTHREAD_MUTEX_ROBUST);
	pthread_mutex_init(&m, &a);

	row(name, "main locks", pthread_mutex_lock(&m), 0);
	row(name, "a thread tries while main holds it", in_thread(try), EBUSY);
	pthread_create(&t, 0, lock, 0);
	usleep(100000);
	row(name, "main unlocks", pthread_mutex_unlock(&m), 0);
	pthread_join(t, &r);
	row(name, "a thread that waited for main", (int)(long)r, 0);

	row(name, "a thread locks and dies", in_thread(die), 0);
	row(name, "main locks after it", pthread_mutex_lock(&m), EOWNERDEAD);
	row(name, "a thread tries before consistent", in_thread(try), EBUSY);
	row(name, "main makes it consistent", pthread_mutex_consistent(&m), 0);
	row(name, "main unlocks it", pthread_mutex_unlock(&m), 0);
	row(name, "a thread locks it again", in_thread(lock), 0);

	row(name, "a thread locks and dies again", in_thread(die), 0);
	row(name, "main locks after it again", pthread_mutex_lock(&m), EOWNERDEAD);
	row(name, "main unlocks without consistent", pthread_mutex_unlock(&m), 0);
	row(name, "a thread locks: lost", in_thread(lock), ENOTRECOVERABLE);
	row(name, "main locks: lost", pthread_mutex_trylock(&m), ENOTRECOVERABLE);
	row(name, "main unlocks what nobody holds", pthread_mutex_unlock(&m), EPERM);
	row(name, "still lost", in_thread(try), ENOTRECOVERABLE);
	pthread_mutex_destroy(&m);
}

static void *after_main(void *arg)
{
	pthread_join(*(pthread_t *)arg, 0);
	row("normal", "a thread locks after main died with it", pthread_mutex_lock(&m), EOWNERDEAD);
	fflush(stdout);
	_exit(failed);
}

int main(void)
{
	static pthread_t self;
	pthread_t t;
	pthread_mutexattr_t a;

	alarm(60);
	rows("normal", PTHREAD_MUTEX_NORMAL, PTHREAD_PROCESS_PRIVATE);
	rows("errorcheck", PTHREAD_MUTEX_ERRORCHECK, PTHREAD_PROCESS_PRIVATE);
	rows("recursive", PTHREAD_MUTEX_RECURSIVE, PTHREAD_PROCESS_PRIVATE);
	rows("shared", PTHREAD_MUTEX_NORMAL, PTHREAD_PROCESS_SHARED);

	pthread_mutexattr_init(&a);
	pthread_mutexattr_setrobust(&a, PTHREAD_MUTEX_ROBUST);
	pthread_mutex_init(&m, &a);
	pthread_mutex_lock(&m);
	self = pthread_self();
	pthread_create(&t, 0, after_main, &self);
	pthread_exit(0);
}
