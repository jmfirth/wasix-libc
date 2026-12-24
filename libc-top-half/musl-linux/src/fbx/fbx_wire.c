/*
 * firebox#B16 L4b: the linux family's translators between libc ABI values
 * (the frozen musl 1.2.6 headers) and WASIX wire values. Every function here
 * is generated from a table in fbx_wire_census.h; the census says which call
 * site uses it and why. Call sites reach these through <common/fbx_wire.h>,
 * which is the identity in the legacy build.
 */
#ifndef __linux__
#error "fbx_wire.c is the linux family's translation layer; the legacy build passes these values through"
#endif

#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <signal.h>
#include <sys/epoll.h>
#include <sys/eventfd.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include "fbx_wasi_api.h"
#include <common/fbx_wire.h>

#include "fbx_wire_types.h"  /* generated from api_wasix.h by Makefile-linux */
#include "fbx_wire_census.h"

/* ---- the census covers every generated wire type ------------------------
 * FBX_WIRE_TYPES lists the types the header has; each must have census rows
 * in both directions (TO and FROM, a NOSITE row counting) or one NONE row. A
 * type with no FBX_CENSUS_<x> is "call to undeclared function
 * 'FBX_CENSUS_<x>'" right here. */
#define FBX_DIR_TO   1
#define FBX_DIR_FROM 2
#define FBX_DIR_NONE 4
#define FBX_DIRBITS(type, dir, ...) FBX_DIR_##dir |
#define FBX_REQUIRE(type) \
	_Static_assert((FBX_CENSUS_##type(FBX_DIRBITS) 0) == (FBX_DIR_TO | FBX_DIR_FROM) || \
	               (FBX_CENSUS_##type(FBX_DIRBITS) 0) == FBX_DIR_NONE, \
	               "census rows for " #type " must cover TO and FROM, or be one NONE row");
FBX_WIRE_TYPES(FBX_REQUIRE)
#undef FBX_REQUIRE

/* ---- the frozen headers' values, pinned ----------------------------------
 * A table row names a Linux constant and the value the frozen headers give
 * it. If the header moved, the row would silently retarget; this stops it. */
#define FBX_PIN(name, value, wire) \
	_Static_assert((name) == (value), #name " is " #value " in the frozen linux headers");
#define FBX_PIN_IDENT(name, value, wire) \
	_Static_assert((name) == (value) && (value) == (wire), \
	               #name " is " #value " in Linux and on the wire (IDENT)");
#define FBX_PIN_IDENT_HOST(name, value) \
	_Static_assert((name) == (value), #name " is " #value "; the host decodes Linux's number");
#define FBX_PIN_UNSUP(name, value) \
	_Static_assert((name) == (value), #name " is " #value " in the frozen linux headers");

FBX_MAP_address_family(FBX_PIN)
FBX_MAP_sock_type(FBX_PIN)
FBX_UNSUP_sock_type(FBX_PIN_UNSUP)
FBX_MAP_advice(FBX_PIN)
FBX_MAP_dl_flags(FBX_PIN)
FBX_MAP_sdflags(FBX_PIN)
FBX_MAP_eventfdflags(FBX_PIN)
FBX_MAP_clockid_extra(FBX_PIN)
FBX_IDENT_whence(FBX_PIN_IDENT)
FBX_IDENT_clockid(FBX_PIN_IDENT)
FBX_IDENT_subclockflags(FBX_PIN_IDENT)
FBX_IDENT_signal(FBX_PIN_IDENT)
FBX_IDENT_sock_proto(FBX_PIN_IDENT)
FBX_IDENT_epoll_ctl(FBX_PIN_IDENT_HOST)
_Static_assert(_NSIG == 65, "both families have 64 signals (fbx_host_contract.h)");
_Static_assert(AT_FDCWD == -100, "Linux AT_FDCWD");
_Static_assert(CLOCK_BOOTTIME == 7, "Linux CLOCK_BOOTTIME (clock_boottime_get, never clock_time_get)");

/* ---- enumerations: one value to one value -------------------------------- */
#define FBX_CASE_TO(name, value, wire) case name: *out = (wire); return 0;
#define FBX_CASE_FROM(name, value, wire) case wire: return name;
#define FBX_CASE_UNSUP(name, value) case name:

int __fbx_wire_af_to(int af, __wasi_address_family_t *out)
{
	switch (af) {
	FBX_MAP_address_family(FBX_CASE_TO)
	}
	return EAFNOSUPPORT;
}

int __fbx_wire_af_from(unsigned wire)
{
	switch (wire) {
	FBX_MAP_address_family(FBX_CASE_FROM)
	}
	return AF_UNSPEC;
}

int __fbx_wire_socktype_to(int type, __wasi_sock_type_t *out)
{
	switch (type) {
	FBX_MAP_sock_type(FBX_CASE_TO)
	FBX_UNSUP_sock_type(FBX_CASE_UNSUP)
		return ESOCKTNOSUPPORT;
	}
	return EINVAL;
}

int __fbx_wire_socktype_from(unsigned wire)
{
	switch (wire) {
	FBX_MAP_sock_type(FBX_CASE_FROM)
	}
	return -1;
}

int __fbx_wire_advice_to(int advice, __wasi_advice_t *out)
{
	switch (advice) {
	FBX_MAP_advice(FBX_CASE_TO)
	}
	return EINVAL;
}

int __fbx_wire_sdflags_to(int how, __wasi_sdflags_t *out)
{
	switch (how) {
	FBX_MAP_sdflags(FBX_CASE_TO)
	}
	return EINVAL;
}

/* A CLOCK_* the wire has no number for but whose clock it does have. Returns
 * 1 and stores the wire clock, or 0 (the caller's EINVAL path). */
int __fbx_wire_clockid_extra(int clock_id, __wasi_clockid_t *out)
{
	switch (clock_id) {
#define FBX_CASE_CLOCK(name, value, wire) case name: *out = (wire); return 1;
	FBX_MAP_clockid_extra(FBX_CASE_CLOCK)
#undef FBX_CASE_CLOCK
	}
	return 0;
}

/* ---- bit sets ------------------------------------------------------------ */
#define FBX_BIT_TO(name, value, wire) if (v & (name)) w |= (wire);
#define FBX_BIT_MASK(name, value, wire) | (name)

/* musl's dlopen ignores bits it does not know; so does this. */
__wasi_dl_flags_t __fbx_wire_dlflags_to(int mode)
{
	int v = mode;
	__wasi_dl_flags_t w = 0;
	FBX_MAP_dl_flags(FBX_BIT_TO)
	return w;
}

/* eventfd2: EFD_SEMAPHORE crosses; EFD_NONBLOCK and EFD_CLOEXEC are fd
 * state the caller applies after creation; any other bit is EINVAL. */
int __fbx_wire_eventfdflags_to(int flags, __wasi_eventfdflags_t *out)
{
	if (flags & ~(EFD_SEMAPHORE | EFD_NONBLOCK | EFD_CLOEXEC))
		return EINVAL;
	int v = flags;
	__wasi_eventfdflags_t w = 0;
	FBX_MAP_eventfdflags(FBX_BIT_TO)
	*out = w;
	return 0;
}

/* ---- raw numbers ---------------------------------------------------------- */
/* A negative number other than AT_FDCWD is no directory, and must not reach
 * the host as one of its own two values. */
int __fbx_wire_dirfd_to(int fd)
{
	return fd == AT_FDCWD ? FBX_WIRE_CWD_FD : fd < 0 ? -1 : fd;
}

/* ---- errno ---------------------------------------------------------------- */
#define FBX_ERRNO_ROW(wasi, e) [__WASI_ERRNO_##wasi] = (e),
static const unsigned char fbx_errno_table[__WASI_ERRNO_PENDING + 1] = {
	[__WASI_ERRNO_SUCCESS] = 0,
	FBX_MAP_errno(FBX_ERRNO_ROW)
};
#undef FBX_ERRNO_ROW
#define FBX_ERRNO_COUNT(wasi, e) + 1
_Static_assert((0 FBX_MAP_errno(FBX_ERRNO_COUNT)) == __WASI_ERRNO_PENDING,
               "FBX_MAP_errno covers every WASI errno 1..PENDING exactly once");
#undef FBX_ERRNO_COUNT

int __fbx_wire_errno_from(unsigned wire)
{
	if (wire > __WASI_ERRNO_PENDING)
		return EIO;
	return fbx_errno_table[wire];
}
