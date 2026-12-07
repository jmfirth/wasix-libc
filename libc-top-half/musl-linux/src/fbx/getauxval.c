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
 *   AT_UID, AT_EUID, AT_GID, AT_EGID  the ids the image started with
 *   AT_SECURE  0: Firebox exec honours no set-user-ID or set-group-ID bit
 *   AT_RANDOM  the address of 16 random bytes, fixed for the process
 *   AT_EXECFN  the pathname the image was exec'd with (firebox#3Y7)
 *
 * Absent on purpose: the ELF image entries (AT_PHDR, AT_PHENT, AT_PHNUM,
 * AT_BASE, AT_ENTRY), AT_SYSINFO_EHDR (there is no vDSO) and AT_PLATFORM,
 * which a wasm module has no truthful value for, and AT_MINSIGSTKSZ, which
 * riscv does not supply (Rust std then uses SIGSTKSZ). AT_EXECFN is absent
 * too when the host recorded no pathname for the image.
 *
 * firebox#3Y7: the vector is built by a constructor, before any program
 * constructor or main, because the kernel's is built at exec: the ids are
 * the ones the image started with (a later set*id() does not move them), and
 * a forked child sees its parent's AT_RANDOM bytes, which it shares on Linux.
 * Built on first use instead, both differed. The constructor is in this
 * object, so a static program that never names getauxval does not pay for it.
 * It takes no lock: in a dynamic main the provider's constructors run before
 * __wasi_init_tp, where pthread_once (which reaches the thread pointer)
 * wedged every process, and no second thread can exist before them. A
 * getauxval from an earlier constructor builds the vector itself.
 *
 * AT_EXECFN is the string the kernel copies to the top of the initial stack:
 * what the caller passed to execve, or the dir/name its PATH walk built,
 * never resolved, and for a #! script the script's own name. Only the host
 * knows it, and argv[0] (the caller's free choice) and /proc/self/exe
 * (resolved) are not it, so it comes from its own import, proc_execfn_get
 * (host: lib/wasix/src/syscalls/wasix/proc_execfn_get.rs). It is declared
 * here rather than in <wasi/api_firebox.h> because the legacy family shares
 * that header and has no AT_EXECFN to give. uutils coreutils takes its applet
 * name from AT_EXECFN on Linux (rustix linux_execfn); without it every
 * multicall invocation printed its usage instead of running.
 */
#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/auxv.h>
#include <wasi/api.h>

#ifdef __wasm64__
#define FBX_WASIX_V1 "wasix_64v1"
#else
#define FBX_WASIX_V1 "wasix_32v1"
#endif

/* (buf, buf_len): *buf_len in is the room at buf; out, strlen + 1 on success
 * and on ERANGE (nothing written). ENOENT: no pathname recorded. */
int32_t __imported_wasix_fbx_proc_execfn_get(intptr_t, intptr_t)
	__attribute__((__import_module__(FBX_WASIX_V1), __import_name__("proc_execfn_get")));

static size_t auxv[2 * 13];
static unsigned char at_random[16];
/* Most pathnames fit; a longer one gets a heap copy. Either lives as long as
 * the process, as the kernel's copy on the stack does. */
static char execfn_buf[256];
static int auxv_built;

static const char *fetch_execfn(void)
{
	size_t len = sizeof execfn_buf;
	uint16_t e = (uint16_t)__imported_wasix_fbx_proc_execfn_get((intptr_t)execfn_buf, (intptr_t)&len);
	if (e == __WASI_ERRNO_SUCCESS) return execfn_buf;
	if (e != __WASI_ERRNO_RANGE) return 0;
	char *heap = malloc(len);
	if (!heap) return 0;
	if ((uint16_t)__imported_wasix_fbx_proc_execfn_get((intptr_t)heap, (intptr_t)&len) == __WASI_ERRNO_SUCCESS)
		return heap;
	free(heap);
	return 0;
}

static void auxv_init(void)
{
	if (auxv_built) return;
	/* random_get fails only on a bad pointer; these bytes are ours. */
	(void)__wasi_random_get(at_random, sizeof at_random);
	const char *execfn = fetch_execfn();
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
	if (execfn) ENT(AT_EXECFN, execfn);
#undef ENT
	auxv[i++] = AT_NULL;
	auxv_built = 1;
}

__attribute__((constructor(52)))
static void auxv_at_start(void)
{
	auxv_init();
}

unsigned long __getauxval(unsigned long item)
{
	auxv_init();
	for (size_t *a = auxv; *a != AT_NULL; a += 2)
		if (*a == item) return a[1];
	errno = ENOENT;
	return 0;
}

weak_alias(__getauxval, getauxval);
