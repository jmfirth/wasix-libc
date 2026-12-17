/*
 * firebox#WAV: malloc must never hand out memory that another party grew between
 * two of its sbrk calls.
 *
 * Several parties grow this linear memory: dlmalloc through sbrk, the mman
 * reservation allocator (anonymous mmap), and the dynamic linker (side-module
 * data and TLS arenas). sbrk owns only the pages it grew (#853). When someone
 * else grew past its region, sbrk's next grow starts a fresh region beyond theirs,
 * so two successive sbrk calls can return non-adjacent ranges. dlmalloc built for
 * a contiguous MORECORE assumes they cannot. When an sbrk fails to extend its top
 * segment and is too small, its "cope with partial failure" path calls sbrk again
 * and adds the second size to the first range, wherever the second range landed.
 * It then hands out the other party's pages. In linux-family CPython those pages
 * were a pymalloc arena from mmap, and its pool headers were overwritten with
 * source text (firebox#WAV).
 *
 * The probe recreates the shape the dynamic linker's brk fence leaves:
 *   1. brk just below the end of sbrk's region, with dlmalloc's top elsewhere;
 *   2. a foreign memory.grow past that region, filled with a sentinel.
 * It then mallocs and fills blocks of increasing size and checks that the
 * sentinel survives. The foreign grow is a raw memory.grow: from sbrk's view it is
 * the same as the reservation allocator's or the host linker's.
 *
 * Output: `ok <row>` or `not ok <row>: <detail>`; exit status = failed rows.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define WASM_PAGE 65536u
#define FOREIGN_PAGES 4u

static uintptr_t mem_end(void) { return (uintptr_t)__builtin_wasm_memory_size(0) * WASM_PAGE; }

static int round_once(size_t size, size_t tail, int *failed)
{
	/* 1. Make sbrk own the current memory end (if others grew past its region,
	 * this grows a fresh region of sbrk's own there), then leave brk `tail` bytes
	 * below that end, where dlmalloc's top does not reach: the fence's shape. */
	if (sbrk(WASM_PAGE) == (void *)-1) return 0;
	uintptr_t end = mem_end(), brk = (uintptr_t)sbrk(0);
	if (end - brk < tail) return 1;
	if (end - brk > tail && sbrk((intptr_t)(end - tail - brk)) == (void *)-1) return 0;
	/* 2. A foreign grow right after it, sentinel-filled. */
	size_t old = __builtin_wasm_memory_grow(0, FOREIGN_PAGES);
	if (old == (size_t)-1) return 0;
	unsigned char *foreign = (unsigned char *)(old * WASM_PAGE);
	memset(foreign, 0xa5, FOREIGN_PAGES * WASM_PAGE);
	/* 3. A malloc that does not fit dlmalloc's top. */
	unsigned char *p = malloc(size);
	if (!p) return 0;
	memset(p, 0x5a, size);
	uintptr_t lo = (uintptr_t)p, hi = lo + size, flo = (uintptr_t)foreign,
	          fhi = flo + FOREIGN_PAGES * WASM_PAGE;
	size_t hit = 0;
	for (size_t i = 0; i < FOREIGN_PAGES * WASM_PAGE; i++)
		if (foreign[i] != 0xa5) hit++;
	if (hit || (lo < fhi && flo < hi)) {
		printf("not ok foreign-grow: malloc(%zu) with a %zu-byte brk tail = [%#lx,%#lx) "
		       "overlaps the foreign grow [%#lx,%#lx); %zu sentinel bytes overwritten\n",
		       size, tail, (unsigned long)lo, (unsigned long)hi, (unsigned long)flo,
		       (unsigned long)fhi, hit);
		(*failed)++;
		return 0;
	}
	return 1;
}

int main(void)
{
	int failed = 0, rounds = 0;
	static const size_t sizes[] = { 24576, 40960, 106496 };
	free(malloc(64)); /* dlmalloc has a top segment */
	for (size_t i = 0; i < sizeof sizes / sizeof *sizes && !failed; i++) {
		for (size_t tail = 0x800; tail <= sizes[i] + 0x4000 && !failed; tail += 0x1000) {
			if (!round_once(sizes[i], tail, &failed)) break;
			rounds++;
		}
	}
	if (!failed && rounds < 32) {
		printf("not ok foreign-grow-rounds: only %d rounds ran\n", rounds);
		failed++;
	}
	if (!failed) printf("ok foreign-grow (%d rounds)\n", rounds);
	return failed;
}
