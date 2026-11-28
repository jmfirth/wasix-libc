#ifndef FBX_WASI_API_H
#define FBX_WASI_API_H

/* firebox#B16 L4a: the one place linux-family code reaches the WASI/WASIX
 * import declarations, and it is internal to the provider.
 *
 * In the legacy family 10 public headers include <wasi/api.h>
 * (__errno_values.h, __header_fcntl.h, __header_time.h, __header_dirent.h,
 * __header_sys_socket.h, __seek.h, __typedef_clockid_t.h, setjmp.h, dlfcn.h,
 * wasi/libc.h), which puts WASI values into every program's ABI. In the linux
 * family a program sees only musl's Linux values; the provider translates at
 * the import boundary, and nothing installed names WASI.
 *
 * Reached by a relative path, never by -I libc-bottom-half/headers/public:
 * that directory is the legacy public tree, and on the include path its
 * WASI-valued <errno.h>, <fcntl.h> and <time.h> would shadow musl's.
 *
 * The wasm32 half of api_wasi.h #errors unless __wasi__ is defined (the wasi
 * triple predefines it, the linux triple does not), and the wasm64 half
 * defines __wasi__ and __wasix__ itself. So define it for the include, then
 * take back whatever this header introduced: a linux TU, the provider's
 * included, must not inherit a WASI identity that code could test.
 *
 * The generated api headers are written to be read as system headers (the
 * legacy build reaches them by -isystem): api_wasix.h redefines api_wasi.h's
 * __WASI_SIGNAL_* with Linux numbering, which -Wall -Werror refuses outside a
 * system header. The pragma gives them the same standing here.
 *
 * In GNU modes a linux triple predefines `unix` and `linux` as 1, and
 * __wasi_addr_u_t has a member named `unix`; set both aside for the include. */

#pragma GCC system_header

#ifdef __wasi__
#define FBX_WASI_API_HAD_WASI
#else
#define __wasi__ 1
#endif
#ifdef __wasix__
#define FBX_WASI_API_HAD_WASIX
#endif

#pragma push_macro("unix")
#pragma push_macro("linux")
#undef unix
#undef linux
/* firebox#B16 L4b: __wasi_process_handles_t has members named stdin, stdout and
 * stderr, which <stdio.h> defines as macros. A provider TU that included
 * <stdio.h> first broke at the header's own offsetof asserts, so the three
 * names are set aside here too and the include order stops mattering. */
#pragma push_macro("stdin")
#pragma push_macro("stdout")
#pragma push_macro("stderr")
#undef stdin
#undef stdout
#undef stderr
#include "../../../../libc-bottom-half/headers/public/wasi/api.h"
#pragma pop_macro("stderr")
#pragma pop_macro("stdout")
#pragma pop_macro("stdin")
#pragma pop_macro("linux")
#pragma pop_macro("unix")

#ifndef FBX_WASI_API_HAD_WASI
#undef __wasi__
#endif
#ifndef FBX_WASI_API_HAD_WASIX
#undef __wasix__
#endif
#undef FBX_WASI_API_HAD_WASI
#undef FBX_WASI_API_HAD_WASIX

#endif
