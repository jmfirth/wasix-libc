#ifndef	_SETJMP_H
#define	_SETJMP_H

#ifdef __cplusplus
extern "C" {
#endif

#include <features.h>

#include <bits/setjmp.h>

typedef struct __jmp_buf_tag {
	__jmp_buf __jb;
	unsigned long __fl;
	unsigned long __ss[128/sizeof(long)];
} jmp_buf[1];

#if __GNUC__ > 4 || (__GNUC__ == 4 && __GNUC_MINOR__ >= 1)
#define __setjmp_attr __attribute__((__returns_twice__))
#else
#define __setjmp_attr
#endif

#if defined(_POSIX_SOURCE) || defined(_POSIX_C_SOURCE) \
 || defined(_XOPEN_SOURCE) || defined(_GNU_SOURCE) \
 || defined(_BSD_SOURCE)
typedef jmp_buf sigjmp_buf;
int sigsetjmp (sigjmp_buf, int) __setjmp_attr;
_Noreturn void siglongjmp (sigjmp_buf, int);

/* firebox#SGG: on wasm the capture and the jump of sigsetjmp/siglongjmp are
 * frame-sensitive. clang lowers setjmp/longjmp to __wasm_setjmp and a
 * try_table landing pad only in the translation unit that calls them, so both
 * halves must compile in the CALLER's frame, as vfork() must. The two halves
 * that are not frame-sensitive, the signal-mask save and restore, stay
 * out-of-line in libc. MEASURED 2026-09-20 (4 arms x 5 trials): macro'ing only
 * sigsetjmp fails 5/5, because an out-of-line siglongjmp cannot reach the
 * caller's landing pad; macro'ing both passes 5/5.
 *
 * The jump spells `longjmp`, not `__wasm_longjmp`, so that it lowers exactly
 * when the caller's setjmp did and the two halves degrade together. The
 * out-of-line sigsetjmp/siglongjmp above stay declared and defined, because
 * autoconf's AC_CHECK_FUNCS(sigsetjmp) is a link probe the macro never sees.
 *
 * The mask lives in __fl/__ss of the riscv-shaped jmp_buf, as in musl. The
 * comma expression saves it BEFORE the capture, so a re-entry by siglongjmp
 * resumes at the setjmp and keeps the mask from the first pass. */
void __firebox_sigsetjmp_record(void *, int);
void __firebox_siglongjmp_restore(void *);
#define sigsetjmp(buf, savesigs) \
	(__firebox_sigsetjmp_record((void *)(buf), (savesigs)), setjmp(buf))
#define siglongjmp(buf, val) \
	(__firebox_siglongjmp_restore((void *)(buf)), longjmp(buf, val))
#endif

#if defined(_XOPEN_SOURCE) || defined(_GNU_SOURCE) \
 || defined(_BSD_SOURCE)
int _setjmp (jmp_buf) __setjmp_attr;
_Noreturn void _longjmp (jmp_buf, int);
#endif

int setjmp (jmp_buf) __setjmp_attr;
_Noreturn void longjmp (jmp_buf, int);

#define setjmp setjmp

#undef __setjmp_attr

#ifdef __cplusplus
}
#endif

#endif
