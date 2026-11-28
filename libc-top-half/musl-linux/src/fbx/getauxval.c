/*
 * firebox#B16 L5f: getauxval(3).
 *
 * A wasm process is not started by an ELF loader, so nothing hands this libc
 * an auxiliary vector. The vector below holds the entries whose Linux meaning
 * the substrate can state truthfully, in riscv's shape (AT_HWCAP present, no
 * AT_HWCAP2); every other type is absent and fails ENOENT, which is what
 * getauxval says for a type the kernel did not supply:
 *
 *   AT_HWCAP   0: no riscv ISA-extension bit describes a wasm machine
 *   AT_PAGESZ  sysconf(_SC_PAGESIZE), the unit mmap works in
 *   AT_CLKTCK  sysconf(_SC_CLK_TCK)
 *   AT_FLAGS   0, as on every Linux arch
 *   AT_UID, AT_EUID, AT_GID, AT_EGID  the ids when first asked. The kernel's
 *              are the ids at exec, so they differ after a set*id() that
 *              comes before the first query.
 *   AT_SECURE  0: Firebox exec honours no set-user-ID or set-group-ID bit
 *   AT_RANDOM  the address of 16 random bytes, fixed for the process
 *
 * Absent on purpose: the ELF image entries (AT_PHDR, AT_PHENT, AT_PHNUM,
 * AT_BASE, AT_ENTRY), AT_SYSINFO_EHDR (there is no vDSO), AT_EXECFN and
 * AT_PLATFORM, which a wasm module has no truthful value for, and
 * AT_MINSIGSTKSZ, which riscv does not supply (Rust std then uses SIGSTKSZ).
 */
#include <errno.h>
#include <pthread.h>
#include <unistd.h>
#include <sys/auxv.h>
#include <wasi/api.h>

static size_t auxv[2 * 12];
static unsigned char at_random[16];
static pthread_once_t auxv_once = PTHREAD_ONCE_INIT;

static void auxv_init(void)
{
	/* random_get fails only on a bad pointer; these bytes are ours. */
	(void)__wasi_random_get(at_random, sizeof at_random);
	size_t i = 0;
#define ENT(t, v) (auxv[i++] = (t), auxv[i++] = (size_t)(v))
	ENT(AT_HWCAP, 0);
	ENT(AT_PAGESZ, sysconf(_SC_PAGESIZE));
	ENT(AT_CLKTCK, sysconf(_SC_CLK_TCK));
	ENT(AT_FLAGS, 0);
	ENT(AT_UID, getuid());
	ENT(AT_EUID, geteuid());
	ENT(AT_GID, getgid());
	ENT(AT_EGID, getegid());
	ENT(AT_SECURE, 0);
	ENT(AT_RANDOM, at_random);
#undef ENT
	auxv[i++] = AT_NULL;
}

unsigned long __getauxval(unsigned long item)
{
	pthread_once(&auxv_once, auxv_init);
	for (size_t *a = auxv; *a != AT_NULL; a += 2)
		if (*a == item) return a[1];
	errno = ENOENT;
	return 0;
}

weak_alias(__getauxval, getauxval);
