/* firebox#B16 L4b: the process-wide wasm exception tag that longjmp throws
 * (setjmplongjmp.c, __builtin_wasm_throw(1, ...)) and every setjmp landing pad
 * catches. Its payload is the pointer to the jmp_buf's throw slot. Exactly one
 * definition per process: the static libc.a carries this object; the shared
 * provider leaves it out and imports env.__c_longjmp from the main (legacy
 * #S0G/#HNX), so a main and its side modules agree on one tag. */
	.globl	__c_longjmp
#ifdef __wasm64__
	.tagtype	__c_longjmp i64
#else
	.tagtype	__c_longjmp i32
#endif
__c_longjmp:
