/* firebox#B16 L4b: musl's internal arch layer is implementation, not ABI, and
 * the same for both families (design B: one source tree); bits/ beside this
 * file is the linux ABI. Reached relatively so the legacy bits/ never shadow it. */
#include "../../../musl/arch/wasm32/syscall_arch.h"

/* firebox#B67: a 64-bit syscall argument on wasm32 is two longs, (lo, hi), in
 * argument order with no alignment padding: riscv32's convention, whose
 * numbers this family uses, and the one src/fbx/syscall.c reads. The legacy
 * family's syscall_arch.h above defines neither. */
#undef __SYSCALL_LL_E
#undef __SYSCALL_LL_O
#define __SYSCALL_LL_E(x) (long)(x), (long)((unsigned long long)(x) >> 32)
#define __SYSCALL_LL_O(x) __SYSCALL_LL_E((x))
