/*
 * firebox#B16 L4b: the translators in libc-top-half/musl-linux/src/fbx/fbx_wire.c,
 * executed. Pure functions, so this runs freestanding (no libc): link it with
 * fbx_wire.o, run the module, and a wrong row traps with its row number in
 * the exit path (`__builtin_trap` after storing it in `fbx_failed_row`).
 * Each expectation is Linux's number in and the WASIX wire number out, or the
 * errno Linux returns for a value the wire cannot carry.
 */
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/eventfd.h>
#include <sys/socket.h>
#include <time.h>
#include "fbx_wasi_api.h"
#include <common/fbx_wire.h>

volatile int fbx_failed_row;
#define CHECK(cond) do { if (!(cond)) { fbx_failed_row = __LINE__; __builtin_trap(); } } while (0)

void _start(void)
{
	__wasi_address_family_t af;
	CHECK(__fbx_wire_af_to(AF_INET, &af) == 0 && af == __WASI_ADDRESS_FAMILY_INET4);
	CHECK(__fbx_wire_af_to(AF_INET6, &af) == 0 && af == __WASI_ADDRESS_FAMILY_INET6);
	CHECK(__fbx_wire_af_to(AF_UNIX, &af) == 0 && af == __WASI_ADDRESS_FAMILY_UNIX);
	CHECK(__fbx_wire_af_to(1 /* legacy AF_INET: Linux's AF_UNIX */, &af) == 0 && af == __WASI_ADDRESS_FAMILY_UNIX);
	CHECK(__fbx_wire_af_to(AF_PACKET, &af) == EAFNOSUPPORT);
	CHECK(__fbx_wire_af_from(__WASI_ADDRESS_FAMILY_INET4) == 2);
	CHECK(__fbx_wire_af_from(__WASI_ADDRESS_FAMILY_INET6) == 10);
	CHECK(__fbx_wire_af_from(__WASI_ADDRESS_FAMILY_UNIX) == 1);
	CHECK(__fbx_wire_af_from(99) == AF_UNSPEC);

	__wasi_sock_type_t st;
	CHECK(__fbx_wire_socktype_to(SOCK_SEQPACKET, &st) == 0 && st == __WASI_SOCK_TYPE_SOCKET_SEQPACKET);
	CHECK(__fbx_wire_socktype_to(SOCK_STREAM, &st) == 0 && st == __WASI_SOCK_TYPE_SOCKET_STREAM);
	CHECK(__fbx_wire_socktype_to(SOCK_RDM, &st) == ESOCKTNOSUPPORT);
	CHECK(__fbx_wire_socktype_to(99, &st) == EINVAL);
	CHECK(__fbx_wire_socktype_from(__WASI_SOCK_TYPE_SOCKET_SEQPACKET) == 5);
	CHECK(__fbx_wire_socktype_from(0) == -1);

	__wasi_advice_t adv;
	CHECK(__fbx_wire_advice_to(POSIX_FADV_SEQUENTIAL, &adv) == 0 && adv == __WASI_ADVICE_SEQUENTIAL);
	CHECK(__fbx_wire_advice_to(POSIX_FADV_RANDOM, &adv) == 0 && adv == __WASI_ADVICE_RANDOM);
	CHECK(__fbx_wire_advice_to(99, &adv) == EINVAL);

	__wasi_sdflags_t sd;
	CHECK(__fbx_wire_sdflags_to(SHUT_RD, &sd) == 0 && sd == __WASI_SDFLAGS_RD);
	CHECK(__fbx_wire_sdflags_to(SHUT_WR, &sd) == 0 && sd == __WASI_SDFLAGS_WR);
	CHECK(__fbx_wire_sdflags_to(SHUT_RDWR, &sd) == 0 && sd == (__WASI_SDFLAGS_RD | __WASI_SDFLAGS_WR));
	CHECK(__fbx_wire_sdflags_to(3, &sd) == EINVAL);

	CHECK(__fbx_wire_dlflags_to(RTLD_NOW | RTLD_GLOBAL) == (__WASI_DL_FLAGS_NOW | __WASI_DL_FLAGS_GLOBAL));
	CHECK(__fbx_wire_dlflags_to(RTLD_NOW | RTLD_NOLOAD) == (__WASI_DL_FLAGS_NOW | __WASI_DL_FLAGS_NOLOAD));
	CHECK(__fbx_wire_dlflags_to(RTLD_LAZY | RTLD_NODELETE) == (__WASI_DL_FLAGS_LAZY | __WASI_DL_FLAGS_NODELETE));
	CHECK(__fbx_wire_dlflags_to(4 /* legacy GLOBAL: Linux NOLOAD */) == __WASI_DL_FLAGS_NOLOAD);

	__wasi_eventfdflags_t ef;
	CHECK(__fbx_wire_eventfdflags_to(EFD_SEMAPHORE | EFD_NONBLOCK | EFD_CLOEXEC, &ef) == 0 && ef == __WASI_EVENTFDFLAGS_SEMAPHORE);
	CHECK(__fbx_wire_eventfdflags_to(EFD_NONBLOCK, &ef) == 0 && ef == 0);
	CHECK(__fbx_wire_eventfdflags_to(1 << 30, &ef) == EINVAL);

	CHECK(__fbx_wire_dirfd_to(AT_FDCWD) == -2);
	CHECK(__fbx_wire_dirfd_to(5) == 5);
	/* No negative number of the program's is one of the host's (firebox#DSG). */
	CHECK(__fbx_wire_dirfd_to(-1) == -1);
	CHECK(__fbx_wire_dirfd_to(-2) == -1);
	CHECK(__fbx_wire_dirfd_to(-3) == -1);

	__wasi_clockid_t ck;
	CHECK(__fbx_wire_clockid_extra(CLOCK_MONOTONIC_RAW, &ck) == 1 && ck == __WASI_CLOCKID_MONOTONIC);
	CHECK(__fbx_wire_clockid_extra(CLOCK_REALTIME_COARSE, &ck) == 1 && ck == __WASI_CLOCKID_REALTIME);
	CHECK(__fbx_wire_clockid_extra(CLOCK_BOOTTIME, &ck) == 0);

	CHECK(__fbx_wire_errno_from(__WASI_ERRNO_SUCCESS) == 0);
	CHECK(__fbx_wire_errno_from(__WASI_ERRNO_NOENT) == 2);
	CHECK(__fbx_wire_errno_from(__WASI_ERRNO_BADF) == 9);
	CHECK(__fbx_wire_errno_from(__WASI_ERRNO_NOTCAPABLE) == EPERM);
	CHECK(__fbx_wire_errno_from(__WASI_ERRNO_PENDING) == EAGAIN);
	CHECK(__fbx_wire_errno_from(__WASI_ERRNO_PENDING + 1) == EIO);
}
