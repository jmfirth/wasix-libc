#ifndef FBX_FNCALL_H
#define FBX_FNCALL_H

/* firebox#DFZ — call a callback the way native Linux does when its real type
 * differs from the type libc calls it through.
 *
 * libc calls the functions a program hands it (thread start routines, TSD
 * destructors, cleanup handlers, atexit, pthread_once, atfork handlers)
 * through one fixed C type. Programs routinely hand it a function of another
 * type: libuv's uv_thread_create_ex puns `void (*)(void *)` into
 * pthread_create's `void *(*)(void *)` through a union, and musl's own
 * thrd_create passes an `int (*)(void *)`. On Linux the call works whenever the
 * difference is invisible to the native calling convention: the callee
 * ignores trailing arguments it does not declare, the caller ignores a result
 * it does not use or reads the low bits of a narrower one, and an int
 * parameter reads the low half of the word it was passed. On wasm,
 * call_indirect checks the callee's exact type, so the same call traps
 * "indirect call type mismatch" before the callee runs.
 *
 * wasm cannot ask a funcref its type, but the host can: WASIX's
 * reflect_signature import, which sigaction() already uses for handler shapes
 * (firebox#SGV, signal/sigaction.c). These helpers ask it for the callee's
 * real signature and call it through that signature, adapting the argument
 * and the result as the native convention would:
 *
 *   - at most `nargs` parameters (0 or 1), each i32 or i64; the word argument
 *     is truncated to an i32 parameter or zero-extended to an i64 one;
 *   - no result, or one i32 or i64 result; an absent result reads as 0, and
 *     an i32 result is sign-extended (C's int-to-intptr_t conversion, as
 *     musl's start_c11 converts a C11 thread's int).
 *
 * Anything else (more parameters than the call site passes, float or vector
 * types, several results, a slot the host cannot resolve) is not a pun the
 * native convention makes work. __fbx_fn_shape then answers
 * __FBX_FN_DECLARED and the caller calls through its declared type, so the
 * call traps exactly as before. So does every call when the host fails the
 * calibration below: a host that answers `() -> ()` for every slot (the JS
 * backend without the dynamic linker's type map) must not turn a declared
 * call into a zero-argument one. */

#include <stdint.h>
#include <wasi/api.h>

#define __FBX_FN_DECLARED (-1)
#define __FBX_FN_NONE 0
#define __FBX_FN_I32 1
#define __FBX_FN_I64 2
#define __FBX_FN_SHAPE(param, result) (((param) << 2) | (result))

typedef void (*__fbx_fn_t)(void);

/* The calibration probe: its real type is (i32) -> (i64), which no host can
 * report by accident. */
static __attribute__((unused)) long long __fbx_fn_probe(int x)
{
	return x;
}

static inline int __fbx_fn_kind(__wasi_wasm_value_type_t t)
{
	if (t == __WASI_WASM_VALUE_TYPE_I32) return __FBX_FN_I32;
	if (t == __WASI_WASM_VALUE_TYPE_I64) return __FBX_FN_I64;
	return __FBX_FN_DECLARED;
}

static inline int __fbx_fn_reflect(__fbx_fn_t fn, int nargs)
{
	__wasi_wasm_value_type_t args[2], res[2];
	__wasi_reflection_result_t rr = { 0 };
	int param = __FBX_FN_NONE, result = __FBX_FN_NONE;
	if (!fn || __wasi_reflect_signature(
			(__wasi_function_pointer_t)(uintptr_t)fn, args, 2, res, 2, &rr))
		return __FBX_FN_DECLARED;
	if (rr.arguments > nargs || rr.results > 1) return __FBX_FN_DECLARED;
	if (rr.arguments && (param = __fbx_fn_kind(args[0])) < 0)
		return __FBX_FN_DECLARED;
	if (rr.results && (result = __fbx_fn_kind(res[0])) < 0)
		return __FBX_FN_DECLARED;
	return __FBX_FN_SHAPE(param, result);
}

/* The shape to call `fn` with, given the `nargs` word arguments the call site
 * passes, or __FBX_FN_DECLARED. */
static inline int __fbx_fn_shape(__fbx_fn_t fn, int nargs)
{
	static volatile signed char trusted = -1;
	if (trusted < 0)
		trusted = __fbx_fn_reflect((__fbx_fn_t)__fbx_fn_probe, 1)
			== __FBX_FN_SHAPE(__FBX_FN_I32, __FBX_FN_I64);
	return trusted ? __fbx_fn_reflect(fn, nargs) : __FBX_FN_DECLARED;
}

/* Call `fn` through `shape` (not __FBX_FN_DECLARED) with `arg`. */
static inline uint64_t __fbx_fn_call(int shape, __fbx_fn_t fn, uintptr_t arg)
{
	uint32_t a32 = (uint32_t)arg;
	uint64_t a64 = (uint64_t)arg;
	switch (shape) {
	case __FBX_FN_SHAPE(__FBX_FN_NONE, __FBX_FN_NONE):
		((void (*)(void))fn)();
		return 0;
	case __FBX_FN_SHAPE(__FBX_FN_NONE, __FBX_FN_I32):
		return (uint64_t)(int64_t)((int32_t (*)(void))fn)();
	case __FBX_FN_SHAPE(__FBX_FN_NONE, __FBX_FN_I64):
		return ((uint64_t (*)(void))fn)();
	case __FBX_FN_SHAPE(__FBX_FN_I32, __FBX_FN_NONE):
		((void (*)(uint32_t))fn)(a32);
		return 0;
	case __FBX_FN_SHAPE(__FBX_FN_I32, __FBX_FN_I32):
		return (uint64_t)(int64_t)((int32_t (*)(uint32_t))fn)(a32);
	case __FBX_FN_SHAPE(__FBX_FN_I32, __FBX_FN_I64):
		return ((uint64_t (*)(uint32_t))fn)(a32);
	case __FBX_FN_SHAPE(__FBX_FN_I64, __FBX_FN_NONE):
		((void (*)(uint64_t))fn)(a64);
		return 0;
	case __FBX_FN_SHAPE(__FBX_FN_I64, __FBX_FN_I32):
		return (uint64_t)(int64_t)((int32_t (*)(uint64_t))fn)(a64);
	default: /* __FBX_FN_SHAPE(__FBX_FN_I64, __FBX_FN_I64) */
		return ((uint64_t (*)(uint64_t))fn)(a64);
	}
}

/* Call a callback whose declared type passes one word and ignores any result
 * (`void (*)(void *)`). */
#define __FBX_CALL_V1(f, x) do { \
	__fbx_fn_t f_ = (__fbx_fn_t)(f); \
	int s_ = __fbx_fn_shape(f_, 1); \
	if (s_ == __FBX_FN_DECLARED) (f)(x); \
	else (void)__fbx_fn_call(s_, f_, (uintptr_t)(x)); \
} while (0)

/* Call a callback whose declared type is `void (*)(void)`. */
#define __FBX_CALL_V0(f) do { \
	__fbx_fn_t f_ = (__fbx_fn_t)(f); \
	int s_ = __fbx_fn_shape(f_, 0); \
	if (s_ == __FBX_FN_DECLARED) (f)(); \
	else (void)__fbx_fn_call(s_, f_, 0); \
} while (0)

#endif
