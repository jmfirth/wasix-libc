#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <limits.h>
#include <stdint.h>
#include <wasi/api.h>
#include <wasi/libc.h>
#include "fbx_host_note.h"

extern char **__wasilibc_environ;

#ifdef __wasilibc_unmodified_upstream
int __execvpe(const char *file, char *const argv[], char *const envp[])
{
	const char *p, *z, *path = getenv("PATH");
	size_t l, k;
	int seen_eacces = 0;

	errno = ENOENT;
	if (!*file)
		return -1;

	if (strchr(file, '/'))
		return execve(file, argv, envp);

	if (!path)
		path = "/usr/local/bin:/bin:/usr/bin";
	k = strnlen(file, NAME_MAX + 1);
	if (k > NAME_MAX)
	{
		errno = ENAMETOOLONG;
		return -1;
	}
	l = strnlen(path, PATH_MAX - 1) + 1;

	for (p = path;; p = z)
	{
		char b[l + k + 1];
		z = __strchrnul(p, ':');
		if (z - p >= l)
		{
			if (!*z++)
				break;
			continue;
		}
		memcpy(b, p, z - p);
		b[z - p] = '/';
		memcpy(b + (z - p) + (z > p), file, k + 1);
		execve(b, argv, envp);
		switch (errno)
		{
		case EACCES:
			seen_eacces = 1;
		case ENOENT:
		case ENOTDIR:
			break;
		default:
			return -1;
		}
		if (!*z++)
			break;
	}
	if (seen_eacces)
		errno = EACCES;
	return -1;
}
#else
/*
 * firebox #54: emit NUL between entries instead of '\n', and end the
 * buffer with a DOUBLE NUL so wrappers can compute the real length.
 *
 * The old '\n' separator broke any argv element containing an embedded
 * newline (multi-line `python3 -c`, bash heredocs, cmake probe
 * scripts, etc.). NUL is illegal inside a C string, so it is a safe
 * separator for the combined argv/envp buffer the WASIX host splits
 * back apart.
 *
 * The firebox wasmer fork accepts both separators for backward compat
 * (NUL preferred, '\n' fallback).
 *
 * The buffer terminates with two zero bytes. The wrappers in
 * __wasixlibc_real.c (proc_exec3, proc_spawn2, proc_spawn) use that
 * double-NUL as their end-of-buffer sentinel for computing `args_len`
 * / `envs_len`, because strlen() stops at the first intra-buffer NUL
 * and would pass a truncated length to the host.
 */
/*
 * firebox#39G: the same packing, but it also hands back the TRUE payload
 * length.
 *
 * The double-NUL end marker described above cannot represent an empty argv
 * element: `foo "" bar` packs to `foo\0\0bar\0\0`, and the `\0\0` that ends
 * the empty element is byte-identical to the end-of-buffer marker. Any scan
 * of this buffer therefore stops early and silently drops every argument
 * after the first empty one — a fail-open the caller cannot see.
 *
 * On Linux an empty argv element is an ordinary string; execve carries it and
 * the child's argc is unchanged. The only way to keep that is to stop
 * deriving the length from the payload — `*out_len` is computed from the
 * entries, so an empty entry is just an entry of length zero and nothing is
 * ambiguous.
 *
 * WHICH length: the trailing sentinel is COUNTED.
 *
 * There are two candidate conventions for a non-empty list, and they differ
 * only in whether the final sentinel is inside the transmitted length:
 *
 *   n entries, sentinel EXCLUDED  ->  `x\0y\0`   (host pops 1 phantom)
 *   n entries, sentinel INCLUDED  ->  `x\0y\0\0` (host pops 2 phantoms)
 *
 * The second is what firebox-rust's `combine_cstrings`
 * (library/std/src/sys/process/unix/wasix.rs) already puts on the wire, and
 * those artifacts cannot be rebuilt in step with libc. So the host has to
 * decode both, and it separates them by asking whether the counted buffer
 * ends in `\0\0`.
 *
 * That test is exact for every list EXCEPT one: a sentinel-excluded buffer
 * whose LAST entry is itself empty also ends in `\0\0`, and is byte-identical
 * to a sentinel-included buffer one element shorter. `{"A", ""}` excluded is
 * `A\0\0`, which is `{"A"}` included. No host-side rule can separate them —
 * MEASURED as exactly that loss (argc 2, not 3) by the `c2 tail` arm of the
 * #39G wire probe.
 *
 * Counting the sentinel here collapses this packer onto the Rust convention,
 * leaving ONE encoding on the wire and no ambiguous case at all. See
 * `split_combined_argv_or_envp` in the wasmer fork's proc_exec3.rs for the
 * decoder's side of this contract.
 *
 * The zero-entry list keeps its own length of 0. `combined` is then a lone
 * `\0`; counting the sentinel would send length 1, which the host splits into
 * a single empty element — `execve(p, (char*[]){NULL}, e)` would reach the
 * child as argc 1 rather than Linux's argc 0. Sending 0 keeps that faithful
 * and matches what every wrapper in this tree already assumed.
 */
char *__wasilibc_exec_combine_strings_len(char *const strings[], size_t *out_len);

char *__wasilibc_exec_combine_strings(char *const strings[])
{
	return __wasilibc_exec_combine_strings_len(strings, NULL);
}

/* The size of the packed strings with the final NUL. A NULL list is an empty
 * one, as Linux takes it (clearenv leaves environ NULL). */
static size_t packed_size(char *const strings[])
{
	size_t size = 1;
	for (; strings && *strings; strings++) size += strlen(*strings) + 1;
	return size;
}

/* Packs into `combined`, which has packed_size() bytes, and returns the length
 * to transmit. */
static size_t pack(char *combined, char *const strings[])
{
	char *combined_p = combined;
	for (char *const *ptr = strings; ptr && *ptr; ptr++)
	{
		memcpy(combined_p, *ptr, strlen(*ptr));
		combined_p += strlen(*ptr);
		*combined_p = '\0';
		combined_p++;
	}
	/* Final NUL. Combined with the separator NUL of the last entry this
	 * produces the `...\0\0` end-of-buffer marker. For an empty argv
	 * (zero entries), combined_p still points at combined[0], so the
	 * whole buffer is a single `\0` — wrappers treat that as length 0. */
	*combined_p = 0;

	/* firebox#39G: the transmitted length, INCLUDING the trailing NUL above,
	 * so this packer is byte-for-byte the convention firebox-rust already
	 * sends. Zero entries stays 0 — see the header comment for both. */
	return combined_p == combined ? 0 : combined_p - combined + 1;
}

char *__wasilibc_exec_combine_strings_len(char *const strings[], size_t *out_len)
{
	char *combined = malloc(packed_size(strings));
	if (combined == NULL)
		return NULL;
	const size_t len = pack(combined, strings);
	if (out_len != NULL)
		*out_len = len;
	return combined;
}

/*
 * firebox#6ZB: execve is async-signal-safe (POSIX 2.4.3), so the memory for its
 * packed strings is not malloc's: a handler that interrupted malloc would wait
 * for ever. It is not the stack's either, which a handler may have little of
 * and which has no guard page here. It is a buffer from memory.grow; one that
 * is given back lies in a slot, is taken by exchange, and is thus never two
 * calls' at a time. The sizes double, so what is lost when a larger one is
 * needed, or when all slots are full, stays small.
 *
 * Memory that is at its limit cannot grow, and what the program has freed is
 * malloc's then, so the buffer is too (size 0), and is freed.
 *
 * A vfork child's exec returns here in the parent's memory, so the buffer is
 * given back on that way too.
 */
#define WASM_PAGE 65536
struct exec_buf { size_t size; char strings[]; };
static struct exec_buf *volatile exec_bufs[8];

static struct exec_buf *exec_buf_take(size_t len)
{
	const size_t want = len + sizeof(struct exec_buf);
	if (want < len || want > PTRDIFF_MAX) return 0;
	for (int i = 0; i < 8; i++) {
		struct exec_buf *b = __atomic_exchange_n(&exec_bufs[i], 0, __ATOMIC_SEQ_CST);
		/* One that is too small is dropped for its successor. */
		if (b && b->size >= want) return b;
	}
	size_t size = WASM_PAGE;
	while (size < want) size *= 2;
	const size_t page = __builtin_wasm_memory_grow(0, size / WASM_PAGE);
	struct exec_buf *b;
	if (page != (size_t)-1) {
		b = (void *)(page * WASM_PAGE);
		b->size = size;
	} else if ((b = malloc(want))) {
		b->size = 0;
	}
	return b;
}

static void exec_buf_give(struct exec_buf *b)
{
	if (!b->size) {
		free(b);
		return;
	}
	for (int i = 0; i < 8; i++) {
		struct exec_buf *none = 0;
		if (__atomic_compare_exchange_n(&exec_bufs[i], &none, b, 0,
				__ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) return;
	}
}

/* firebox#39G: length-carrying wrapper, defined in __wasixlibc_real.c. */
__wasi_errno_t __wasilibc_proc_exec3_n(const char *name, const char *args,
									   size_t args_len, const char *envs,
									   size_t envs_len,
									   __wasi_bool_t search_path,
									   const char *path);

int __execvpe(const char *path, char *const argv[], char *const envp[], uint8_t use_path)
{
	const size_t argv_size = packed_size(argv);
	struct exec_buf *buf = exec_buf_take(argv_size + packed_size(envp));
	if (!buf) {
		errno = ENOMEM;
		return -1;
	}
	char *combined_argv = buf->strings, *combined_env = buf->strings + argv_size;
	const size_t argv_len = pack(combined_argv, argv);
	const size_t env_len = pack(combined_env, envp);

	/* firebox#39G: pass the packed length rather than letting the wrapper
	 * rediscover it with a double-NUL scan, which truncates at the first
	 * empty argument.
	 *
	 * PATH only for a search: without one the host has no use for it, and the
	 * first getenv may allocate the environment (firebox#6ZB). */
	/* firebox#A70: what is pending goes along with it. */
	struct __fbx_host_note note;
	__fbx_note_pending(&note);
	int e = __wasilibc_proc_exec3_n(
		path, combined_argv, argv_len, combined_env, env_len,
		use_path ? __WASI_BOOL_TRUE : __WASI_BOOL_FALSE, use_path ? getenv("PATH") : NULL);
	__fbx_note_done(&note);

	exec_buf_give(buf);
#ifdef __wasm_exception_handling__
	extern _Noreturn void __vfork_restore();
	if (e == 0) {
		__vfork_restore();
	}
#endif

	// A return from proc_exec automatically means it failed
	/* firebox#87F/#XBX — TRANSLATE the WASI errno into the guest's own
	 * numbering before it becomes `errno`. `__wasilibc_proc_exec3_n` is
	 * DECLARED `__wasi_errno_t` (line 174 above, defined in
	 * libc-bottom-half/sources/__wasixlibc_real.c, which hands back
	 * `(uint16_t) ret` straight off the `wasix_64v1::proc_exec3` import) — so
	 * `e` holds a HOST value, and assigning `int e` from it is only a type
	 * laundering, not a conversion. Publishing it raw put a number that is NOT
	 * AN ERRNO in this guest into `errno`, because #87F moved this libc's errno
	 * space onto Linux values while the wire stayed WASI-numbered:
	 *
	 *     binary not found   host NOENT  = 44 -> guest 44 is ECHRNG, which has
	 *                        no row in musl's __strerror.h, so perror falls
	 *                        through to the index-0 row and prints "Success"
	 *     not executable     host ACCES  =  2 -> guest ENOENT, so perror prints
	 *                        "No such file or directory" for a PERMISSION error
	 *     bad format         host NOEXEC = 45 -> no row -> "Success"
	 *
	 * The first and third are the `Cannot fork: Success` fail-open again, now on
	 * exec: a FAILING call reports success and invariant 3 admits no deferral
	 * for it. The second is worse, and is #XBX's prediction word for word —
	 * "a plausible wrong errno with nothing to flag it". A shell that tells
	 * "command not found" from "permission denied" by `errno == ENOENT` takes
	 * the wrong branch in silence, and its 127-vs-126 exit codes invert.
	 *
	 * This is the same carrier class #XBX fixed in `epoll_ctl` (src/linux/epoll.c)
	 * and that `_Fork.c` carried; the sibling wrapper one file over,
	 * `__wasilibc_proc_spawn2_n`, was already translated at posix_spawn.c's
	 * `return __wasilibc_errno_from_wasi(err)`. The rule broken here is stated at
	 * `libc-bottom-half/headers/public/__errno_values.h`: runtime callers use
	 * `__wasilibc_errno_from_wasi()`, because an unmapped guest number is
	 * indistinguishable from a real errno at the call site.
	 *
	 * Translating HERE and not at the call above is deliberate: the
	 * `__wasm_exception_handling__` arm compares `e == 0`, and SUCCESS is 0 in
	 * both spaces, so `e` stays host-space for exactly as long as it is only
	 * tested against success. `errno` is the one place it crosses.
	 *
	 * Blast radius, all of it inheriting this one line: `execve` (execve.c
	 * forwards here with use_path=0), `execv`, `execvp`, `execvpe`, and
	 * `posix_spawn`/`posix_spawnp` — whose child frame does `ret = -errno`
	 * (posix_spawn.c) on the errno THIS line sets, which is what `system()` and
	 * `popen()` then report. Those three sites are already guest-space and
	 * correct; they were reporting a host number only because this one handed
	 * them one. */
	errno = __wasilibc_errno_from_wasi((__wasi_errno_t)e);
	return -1;
}
#endif

int __execvp(const char *file, char *const argv[])
{
#ifndef __wasilibc_unmodified_upstream
	__wasilibc_ensure_environ();
#endif
	return __execvpe(file, argv, __wasilibc_environ, 1);
}

weak_alias(__execvp, execvp);

/* execvpe(file, argv, envp) is the GNU extension: PATH search like execvp, but
 * with a caller-supplied environment. It CANNOT be an alias of __execvp, which
 * takes two parameters and supplies __wasilibc_environ itself -- that alias gave
 * the symbol a two-parameter type and was wrong from the day it was written. It
 * stayed invisible only because nothing DECLARED execvpe, so no translation unit
 * ever compared the alias's type against a prototype; firebox#H18/#DEK adding
 * the declaration to <unistd.h> is what turned it into a build error. Give it a
 * real definition instead, forwarding to the live four-parameter __execvpe with
 * use_path=1. (firebox #P47)
 */
int __execvpe_env(const char *file, char *const argv[], char *const envp[])
{
	return __execvpe(file, argv, envp, 1);
}

weak_alias(__execvpe_env, execvpe);
