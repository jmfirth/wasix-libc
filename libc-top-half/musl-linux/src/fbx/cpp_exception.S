/* firebox#B16 L10: the process-wide wasm exception tag that C++ throws
 * (libunwind's _Unwind_RaiseException) and every catch and cleanup pad
 * catches; libc's main and thread-start guard (__wasilibc_cxx_guard.c) catches
 * it too, to hand an uncaught exception to libc++abi. Its payload is the
 * pointer to the _Unwind_Exception. Exactly one definition per process, as
 * __c_longjmp's (c_longjmp.S): the static libc.a carries this object, so a
 * -static C++ program links (MEASURED: without it, `undefined symbol:
 * __cpp_exception` from libunwind.a and the guard); the shared provider
 * leaves it out and imports env.__cpp_exception, which a PIE main imports
 * through the sysroot's firebox-loader.stub, so a process agrees on one tag. */
	.globl	__cpp_exception
#ifdef __wasm64__
	.tagtype	__cpp_exception i64
#else
	.tagtype	__cpp_exception i32
#endif
__cpp_exception:
