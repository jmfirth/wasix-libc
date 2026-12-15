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
 * The validate, type, fixed0 and noreplace0 rows are firebox#8G8: the
 * mapping-type field as Linux's do_mmap reads it (MAP_SHARED_VALIDATE checks
 * its flags against the legacy set), and a fixed request at address 0, which
 * Linux refuses and which once succeeded here at another address.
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
#include <stdint.h>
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

static int mapfile = -1;

/* The mmap must fail with `want`. */
static int map_fails(void *addr, int flags, int fd, size_t len, int want)
{
	errno = 0;
	void *p = mmap(addr, len, PROT_READ | PROT_WRITE, flags, fd, 0);
	if (p != MAP_FAILED) {
		WHY("mapped at %p, want errno=%d (%s)", p, want, strerror(want));
		munmap(p, len);
		return 0;
	}
	if (errno != want) WHY("errno=%d (%s), want %d (%s)", errno, strerror(errno), want, strerror(want));
	return errno == want;
}

/* Map 8 KiB of `mapfile` with `flags` (at `addr`, which a fixed request must
 * get), store through the mapping, unmap, and read the file back: a shared
 * mapping's store reaches it. */
static int map_shares(void *addr, int flags)
{
	char zero[8192] = {0}, c = 0;
	if (pwrite(mapfile, zero, sizeof zero, 0) != (ssize_t)sizeof zero) {
		WHY("pwrite errno=%d", errno);
		return 0;
	}
	errno = 0;
	char *p = mmap(addr, 8192, PROT_READ | PROT_WRITE, flags, mapfile, 0);
	if (p == MAP_FAILED) {
		WHY("mmap failed errno=%d (%s)", errno, strerror(errno));
		return 0;
	}
	int at = addr == NULL || (void *)p == addr;
	if (!at) WHY("mapped at %p, asked for %p", (void *)p, addr);
	p[0] = 'x';
	int unmapped = munmap(p, 8192) == 0;
	int shared = pread(mapfile, &c, 1, 0) == 1 && c == 'x';
	if (at && !unmapped) WHY("munmap errno=%d", errno);
	else if (at && !shared) WHY("the store did not reach the file");
	return at && unmapped && shared;
}

/* A free, 64 KiB-aligned address: map a megabyte, unmap it, use its middle. */
static void *hole(void)
{
	char *p = mmap(NULL, 1 << 20, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	if (p == MAP_FAILED) return NULL;
	munmap(p, 1 << 20);
	return (void *)(((uintptr_t)p + (1 << 19)) & ~(uintptr_t)0xffff);
}

/*
 * firebox#8G8: MAP_SHARED_VALIDATE is MAP_SHARED that refuses, EOPNOTSUPP,
 * any flag outside the kernel's legacy set (MAP_SYNC, MAP_FIXED_NOREPLACE,
 * unknown bits), and is EINVAL on an anonymous mapping. Plain MAP_SHARED
 * ignores unknown bits. A type that is neither shared nor private is EINVAL.
 */
static void validate_rows(void)
{
	static const struct { const char *name; int flag; } hints[] = {
		{"none", 0},
		{"NORESERVE", MAP_NORESERVE},
		{"POPULATE", MAP_POPULATE},
		{"NONBLOCK", MAP_NONBLOCK},
		{"LOCKED", MAP_LOCKED},
		{"STACK", MAP_STACK},
		{"DENYWRITE", MAP_DENYWRITE},
		{"EXECUTABLE", MAP_EXECUTABLE},
		/* MAP_UNINITIALIZED, unnamed in musl's header: in the legacy set. */
		{"UNINITIALIZED", 0x4000000},
	};
	for (unsigned h = 0; h < sizeof hints / sizeof hints[0]; h++) {
		char row[96];
		snprintf(row, sizeof row, "validate.%s.shares", hints[h].name);
		ROW(row, map_shares(NULL, MAP_SHARED_VALIDATE | hints[h].flag));
	}
	ROW("validate.anon", map_fails(NULL, MAP_SHARED_VALIDATE | MAP_ANONYMOUS, -1, 8192, EINVAL));
	ROW("validate.SYNC", map_fails(NULL, MAP_SHARED_VALIDATE | MAP_SYNC, mapfile, 8192, EOPNOTSUPP));
	ROW("validate.FIXED_NOREPLACE",
	    map_fails(hole(), MAP_SHARED_VALIDATE | MAP_FIXED_NOREPLACE, mapfile, 8192, EOPNOTSUPP));
	static const int unknown[] = {0x200000, 0x400000, 0x800000};
	for (unsigned u = 0; u < sizeof unknown / sizeof unknown[0]; u++) {
		char row[96];
		snprintf(row, sizeof row, "validate.bit-%#x", unknown[u]);
		ROW(row, map_fails(NULL, MAP_SHARED_VALIDATE | unknown[u], mapfile, 8192, EOPNOTSUPP));
		snprintf(row, sizeof row, "shared.bit-%#x.shares", unknown[u]);
		ROW(row, map_shares(NULL, MAP_SHARED | unknown[u]));
	}
	ROW("type.none", map_fails(NULL, MAP_ANONYMOUS, -1, 8192, EINVAL));
	ROW("type.0xf", map_fails(NULL, 0x0f | MAP_ANONYMOUS, -1, 8192, EINVAL));
}

/*
 * firebox#8G8: a fixed request at address 0 is below mmap_min_addr: EPERM,
 * which musl's mmap rewrites to ENOMEM for an anonymous request without
 * MAP_FIXED (MAP_FIXED_NOREPLACE alone); glibc passes the kernel's EPERM on.
 * It must never succeed at another address. The control maps MAP_FIXED at a
 * free address and gets it.
 */
static void fixed0_rows(void)
{
#ifdef __GLIBC__
	const int anon_noreplace = EPERM;
#else
	const int anon_noreplace = ENOMEM;
#endif
	ROW("fixed.hole.file-shared.shares", map_shares(hole(), MAP_SHARED | MAP_FIXED));
	static const struct { const char *name; int flags; int file; } kinds[] = {
		{"anon-private", MAP_PRIVATE | MAP_ANONYMOUS, 0},
		{"anon-shared", MAP_SHARED | MAP_ANONYMOUS, 0},
		{"file-private", MAP_PRIVATE, 1},
		{"file-shared", MAP_SHARED, 1},
	};
	for (unsigned k = 0; k < sizeof kinds / sizeof kinds[0]; k++) {
		int fd = kinds[k].file ? mapfile : -1;
		char row[96];
		snprintf(row, sizeof row, "fixed0.%s", kinds[k].name);
		ROW(row, map_fails(NULL, kinds[k].flags | MAP_FIXED, fd, 8192, EPERM));
		snprintf(row, sizeof row, "noreplace0.%s", kinds[k].name);
		ROW(row, map_fails(NULL, kinds[k].flags | MAP_FIXED_NOREPLACE, fd, 8192,
		                   kinds[k].file ? EPERM : anon_noreplace));
	}
	ROW("fixed0.length0", map_fails(NULL, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0, EINVAL));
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
	char path[512];
	snprintf(path, sizeof path, "%s/mf_map", scratch);
	mapfile = open(path, O_RDWR | O_CREAT | O_TRUNC, 0644);
	if (mapfile < 0 || ftruncate(mapfile, 8192)) WHY("setup %s errno=%d", path, errno);
	ROW("map.setup", mapfile >= 0);
	if (mapfile >= 0) {
		validate_rows();
		fixed0_rows();
		close(mapfile);
		unlink(path);
	}
	fob_rows();
	printf("# %d failed\n", failures);
	return failures;
}
