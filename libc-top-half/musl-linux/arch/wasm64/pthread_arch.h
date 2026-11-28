/* firebox#B16 L4b: musl's internal arch layer is implementation, not ABI, and
 * the same for both families (design B: one source tree); bits/ beside this
 * file is the linux ABI. Reached relatively so the legacy bits/ never shadow it. */
#include "../../../musl/arch/wasm64/pthread_arch.h"
