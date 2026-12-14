/*
 * firebox#NMM: mmap flags that are hints on Linux, and the mapping LLVM's
 * FileOutputBuffer makes for every output it writes.
 *
 * Every row asserts what Linux does, so the source is its own oracle: on the
 * pinned Docker references (Alpine abbc135a7d39, Debian 37e6c80085f8) every
 * row prints `ok`, and under `firebox run` it must print the same lines.
 *
 * The flag rows map 8 KiB with each hint on four kinds of mapping (anonymous
 * and file-backed, private and shared), store at both ends, read back and
 * unmap. Linux accepts every one of these hints on every kind; a libc that
 * refuses one fails a portable program at its first mmap (#NMM: MAP_NORESERVE
 * was refused with EINVAL).
 *
 * The fob rows replay llvm/lib/Support/FileOutputBuffer.cpp's on-disk path
 * onto an existing read-only output, as `wasm-ld -o out` does when `out` is
 * 0444: create <out>.tmpNNNNNNN, ftruncate it, map it
 * PROT_READ|PROT_WRITE, MAP_SHARED|MAP_NORESERVE (mapped_file_region adds
 * MAP_NORESERVE wherever it is defined), write through the mapping, unmap,
 * then rename it over the output. Linux replaces the read-only file: the
 * output gets the new bytes and the temporary file's mode.
 *
 * Usage: mf <scratch-dir>
 * Output: `ok <row>` or `not ok <row>: <detail>`; the exit status is the
 * number of failed rows.
 *
 * Build (Linux): cc -o mf mf.c
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

static int failures;
static char detail[256];

/* WHY may run before ROW or inside its condition; ROW clears it after use. */
#define WHY(...) snprintf(detail, sizeof detail, __VA_ARGS__)
#define ROW(name, cond)                                                        \
	do {                                                                       \
		int row_ok_ = (cond);                                                  \
		if (row_ok_) printf("ok %s\n", name);                                  \
		else { failures++; printf("not ok %s: %s\n", name, detail); }          \
		detail[0] = 0;                                                         \
		fflush(stdout);                                                        \
	} while (0)

static const char *scratch;

/* Map 8 KiB with `flags` (on `fd`, or anonymous), store at both ends, read
 * back, unmap. */
static int map_rw(int flags, int fd)
{
	errno = 0;
	char *p = mmap(NULL, 8192, PROT_READ | PROT_WRITE, flags, fd, 0);
	if (p == MAP_FAILED) {
		WHY("mmap failed errno=%d (%s)", errno, strerror(errno));
		return 0;
	}
	p[0] = 'x';
	p[8191] = 'y';
	int back = p[0] == 'x' && p[8191] == 'y';
	if (munmap(p, 8192)) {
		WHY("munmap failed errno=%d", errno);
		return 0;
	}
	if (!back) WHY("stores did not read back");
	return back;
}

static void flag_rows(void)
{
	char path[512];
	snprintf(path, sizeof path, "%s/mf_file", scratch);
	int fd = open(path, O_RDWR | O_CREAT | O_TRUNC, 0644);
	if (fd < 0 || ftruncate(fd, 8192)) {
		WHY("setup %s errno=%d", path, errno);
		ROW("flags.setup", 0);
		return;
	}
	static const struct { const char *name; int flag; } hints[] = {
		{"NORESERVE", MAP_NORESERVE},
		{"POPULATE", MAP_POPULATE},
		{"NONBLOCK", MAP_NONBLOCK},
		{"POPULATE|NONBLOCK", MAP_POPULATE | MAP_NONBLOCK},
		{"LOCKED", MAP_LOCKED},
		{"STACK", MAP_STACK},
		{"DENYWRITE", MAP_DENYWRITE},
		{"EXECUTABLE", MAP_EXECUTABLE},
	};
	static const struct { const char *name; int flags; int file; } kinds[] = {
		{"anon-private", MAP_PRIVATE | MAP_ANONYMOUS, 0},
		{"anon-shared", MAP_SHARED | MAP_ANONYMOUS, 0},
		{"file-private", MAP_PRIVATE, 1},
		{"file-shared", MAP_SHARED, 1},
	};
	for (unsigned h = 0; h < sizeof hints / sizeof hints[0]; h++)
		for (unsigned k = 0; k < sizeof kinds / sizeof kinds[0]; k++) {
			char row[96];
			snprintf(row, sizeof row, "flags.%s.%s", hints[h].name, kinds[k].name);
			ROW(row, map_rw(kinds[k].flags | hints[h].flag, kinds[k].file ? fd : -1));
		}
	close(fd);
	unlink(path);
}

static void fob_rows(void)
{
	char out[512], tmp[512];
	snprintf(out, sizeof out, "%s/mf_out", scratch);
	snprintf(tmp, sizeof tmp, "%s/mf_out.tmp1234567", scratch);
	unlink(tmp);
	unlink(out);
	int o = open(out, O_WRONLY | O_CREAT | O_TRUNC, 0644);
	int set = o >= 0 && write(o, "old", 3) == 3;
	if (o >= 0) close(o);
	set = set && chmod(out, 0444) == 0;
	if (!set) WHY("setup %s errno=%d", out, errno);
	ROW("fob.setup-readonly-output", set);
	if (!set) return;

	umask(022);
	int fd = open(tmp, O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0777);
	if (fd < 0) WHY("open errno=%d", errno);
	ROW("fob.create-temporary", fd >= 0);
	if (fd < 0) return;
	int sized = ftruncate(fd, 8192) == 0;
	if (!sized) WHY("ftruncate errno=%d", errno);
	ROW("fob.ftruncate", sized);
	errno = 0;
	char *p = mmap(NULL, 8192, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_NORESERVE, fd, 0);
	if (p == MAP_FAILED) WHY("mmap errno=%d (%s)", errno, strerror(errno));
	ROW("fob.map-shared-noreserve", p != MAP_FAILED);
	close(fd);
	if (p == MAP_FAILED) {
		unlink(tmp);
		return;
	}
	memcpy(p, "\0asm-mf", 7);
	p[8191] = 'z';
	int unmapped = munmap(p, 8192) == 0;
	if (!unmapped) WHY("munmap errno=%d", errno);
	ROW("fob.unmap", unmapped);
	int renamed = rename(tmp, out) == 0;
	if (!renamed) WHY("rename errno=%d (%s)", errno, strerror(errno));
	ROW("fob.rename-over-readonly", renamed);
	if (!renamed) {
		unlink(tmp);
		return;
	}
	struct stat st;
	char head[8] = {0}, tail = 0;
	int r = open(out, O_RDONLY);
	int got = r >= 0 && stat(out, &st) == 0 && read(r, head, 7) == 7 &&
	          lseek(r, 8191, SEEK_SET) == 8191 && read(r, &tail, 1) == 1;
	if (r >= 0) close(r);
	int same = got && !memcmp(head, "\0asm-mf", 7) && tail == 'z' && st.st_size == 8192 &&
	           (st.st_mode & 07777) == 0755;
	if (!same)
		WHY("got=%d size=%lld mode=%o head-ok=%d tail=%c", got, (long long)st.st_size,
		    (unsigned)(st.st_mode & 07777), !memcmp(head, "\0asm-mf", 7), tail ? tail : '?');
	ROW("fob.output-replaced", same);
	unlink(out);
}

int main(int argc, char **argv)
{
	if (argc < 2) {
		fprintf(stderr, "usage: %s <scratch-dir>\n", argv[0]);
		return 100;
	}
	scratch = argv[1];
	flag_rows();
	fob_rows();
	printf("# %d failed\n", failures);
	return failures;
}
