/* firebox#B16 F: musl's GENERIC fenv, not riscv's. WebAssembly has no
 * floating-point status flags and one rounding mode (round-to-nearest,
 * ties-to-even; the spec fixes it). C11 7.6p6/p8 define FE_<exception> and
 * FE_<direction> only for exceptions and directions the implementation
 * supports through <fenv.h>, so declaring riscv's five flags and three extra
 * directions would advertise a capability the substrate cannot provide and turn
 * feraiseexcept/fetestexcept into false successes. Their absence is the
 * standard discovery path (#ifdef FE_INVALID). musl does the same for its
 * soft-float arches. */
#define FE_ALL_EXCEPT 0
#define FE_TONEAREST  0

typedef unsigned long fexcept_t;

typedef struct {
	unsigned long __cw;
} fenv_t;

#define FE_DFL_ENV      ((const fenv_t *) -1)
