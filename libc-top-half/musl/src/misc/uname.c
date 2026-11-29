#include <sys/utsname.h>
#if defined(__linux__)
#include <errno.h>
#include "common/fbx_wire.h"
#if defined(__wasm64__)
#define WASIX_MODULE "wasix_64v1"
#else
#define WASIX_MODULE "wasix_32v1"
#endif
__attribute__((import_module(WASIX_MODULE), import_name("uname")))
extern int __wasix_uname(struct utsname *);
#elif defined(__wasilibc_unmodified_upstream)
#include "syscall.h"
#else
#include <string.h>
#endif

int uname(struct utsname *uts)
{
#if defined(__linux__)
	int error = __wasix_uname(uts);
	if (error == 0) return 0;
	// The import writes the fixed-width Linux utsname. Translate its WASI errno.
	errno = __fbx_wire_errno_from(error);
	return -1;
#elif defined(__wasilibc_unmodified_upstream)
	return syscall(SYS_uname, uts);
#else
	// Just fill in the fields with placeholder values.
	strcpy(uts->sysname, "wasi");
	strcpy(uts->nodename, "wasmer.sh");
	strcpy(uts->release, "0.0.0");
	strcpy(uts->version, "0.0.0");
#if defined(__wasm32__)
	strcpy(uts->machine, "wasm32");
#elif defined(__wasm64__)
	strcpy(uts->machine, "wasm64");
#else
	strcpy(uts->machine, "unknown");
#endif
#ifdef _GNU_SOURCE
	strcpy(uts->domainname, "(none)");
#else
	strcpy(uts->__domainname, "(none)");
#endif
	return 0;
#endif
}
