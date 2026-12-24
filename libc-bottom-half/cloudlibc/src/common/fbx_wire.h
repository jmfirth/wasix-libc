// firebox#B16 L4b -- the translation points between libc ABI values and WASIX
// wire values, for the call sites that used to pass a value straight through.
//
// One source tree builds two providers. In the LEGACY build these are the
// identity: the legacy headers define AF_INET as __WASI_ADDRESS_FAMILY_INET4,
// SHUT_RD as __WASI_SDFLAGS_RD and so on, so passing the value through was
// already the translation, and inlining the identity leaves the legacy objects
// byte for byte as they were. In the LINUX build (the frozen musl 1.2.6
// headers, __linux__) they are real translators, defined in
// libc-top-half/musl-linux/src/fbx/fbx_wire.c from the census in
// libc-top-half/musl-linux/src/internal/fbx_wire_census.h. That census says
// which wire type each site carries and why the other sites need nothing.
//
// The `_to` functions return 0 and store the wire value, or return the Linux
// errno the call must fail with (the value has no wire counterpart). Callers
// assign it to errno; it is a guest errno, never a WASI one. The `_from`
// functions return the libc value for a wire value.

#ifndef COMMON_FBX_WIRE_H
#define COMMON_FBX_WIRE_H

// firebox#DSG -- the two directory arguments of a path import that are no
// descriptor, in both families: the process's current directory, and the root
// of its file system (for an absolute name). The host keeps the current
// directory as an object, as Linux does, so a name goes to it as the program
// wrote it. Host: lib/wasix/src/fs/cwd.rs in the wasmer fork.
#define FBX_WIRE_CWD_FD (-2)
#define FBX_WIRE_ROOT_FD (-3)

// The one of the two that `path` is looked up from, or -1 with errno (chdir.c).
__attribute__((__visibility__("hidden")))
int __wasilibc_path_dirfd(const char *path);

#ifdef __linux__

// L4a: the linux family reaches the imports only through its internal header.
#include "fbx_wasi_api.h"


int __fbx_wire_af_to(int af, __wasi_address_family_t *out);
int __fbx_wire_af_from(unsigned wire);
int __fbx_wire_socktype_to(int type, __wasi_sock_type_t *out);
int __fbx_wire_socktype_from(unsigned wire);
int __fbx_wire_advice_to(int advice, __wasi_advice_t *out);
int __fbx_wire_sdflags_to(int how, __wasi_sdflags_t *out);
__wasi_dl_flags_t __fbx_wire_dlflags_to(int mode);
int __fbx_wire_eventfdflags_to(int flags, __wasi_eventfdflags_t *out);
int __fbx_wire_dirfd_to(int fd);
int __fbx_wire_clockid_extra(int clock_id, __wasi_clockid_t *out);
int __fbx_wire_errno_from(unsigned wire);

#else

#include <wasi/api.h>

static inline int __fbx_wire_af_to(int af, __wasi_address_family_t *out) {
  *out = (__wasi_address_family_t)af;
  return 0;
}
static inline int __fbx_wire_af_from(unsigned wire) { return (int)wire; }
static inline int __fbx_wire_socktype_to(int type, __wasi_sock_type_t *out) {
  *out = (__wasi_sock_type_t)type;
  return 0;
}
static inline int __fbx_wire_socktype_from(unsigned wire) { return (int)wire; }
static inline int __fbx_wire_advice_to(int advice, __wasi_advice_t *out) {
  *out = (__wasi_advice_t)advice;
  return 0;
}
static inline int __fbx_wire_sdflags_to(int how, __wasi_sdflags_t *out) {
  *out = (__wasi_sdflags_t)how;
  return 0;
}
static inline __wasi_dl_flags_t __fbx_wire_dlflags_to(int mode) {
  return (__wasi_dl_flags_t)mode;
}
// The legacy AT_FDCWD is the wire value. No other negative number is a
// directory, FBX_WIRE_ROOT_FD included.
static inline int __fbx_wire_dirfd_to(int fd) {
  return fd == FBX_WIRE_CWD_FD || fd >= 0 ? fd : -1;
}

#endif

#endif
