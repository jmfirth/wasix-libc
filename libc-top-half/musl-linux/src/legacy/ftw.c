/*
 * firebox#B16 L5 (#R5H): musl's ftw passes its three-argument callback to
 * nftw cast to nftw's four-argument type. Native ABIs tolerate the extra
 * argument; wasm checks every indirect call's signature and traps
 * ("indirect call type mismatch", MEASURED on the first run of
 * test/linux/linux-only). So the callback goes through a four-argument
 * trampoline that drops the FTW record, with the user's function kept per
 * thread and restored on return so a callback may itself call ftw.
 */
#include <ftw.h>

static _Thread_local int (*cur)(const char *, const struct stat *, int);

static int tramp(const char *path, const struct stat *st, int type, struct FTW *ftw)
{
	return cur(path, st, type);
}

int ftw(const char *path, int (*fn)(const char *, const struct stat *, int), int fd_limit)
{
	int (*save)(const char *, const struct stat *, int) = cur;
	cur = fn;
	int r = nftw(path, tramp, fd_limit, FTW_PHYS);
	cur = save;
	return r;
}
