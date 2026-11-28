/* firebox#B16 F: musl's generic bits/stdint.h, with the pointer-sized limits
 * spelled `long`/`unsigned long` because wasm32 intptr_t/ptrdiff_t/size_t are
 * `long`/`unsigned long` (see _Addr in bits/alltypes.h). C11 7.20.2/7.20.3
 * require each limit to have the promoted type of its typedef; the values are
 * the generic ILP32 ones unchanged. */
typedef int32_t int_fast16_t;
typedef int32_t int_fast32_t;
typedef uint32_t uint_fast16_t;
typedef uint32_t uint_fast32_t;

#define INT_FAST16_MIN  INT32_MIN
#define INT_FAST32_MIN  INT32_MIN

#define INT_FAST16_MAX  INT32_MAX
#define INT_FAST32_MAX  INT32_MAX

#define UINT_FAST16_MAX UINT32_MAX
#define UINT_FAST32_MAX UINT32_MAX

#define INTPTR_MIN      (-1-0x7fffffffL)
#define INTPTR_MAX      (0x7fffffffL)
#define UINTPTR_MAX     (0xffffffffUL)
#define PTRDIFF_MIN     (-1-0x7fffffffL)
#define PTRDIFF_MAX     (0x7fffffffL)
#define SIZE_MAX        (0xffffffffUL)
