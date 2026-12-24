#define a_pre_llsc() (__sync_synchronize())
#define a_post_llsc() (__sync_synchronize())

#define a_barrier() (__sync_synchronize())
#define a_cas(p, t, s) (__sync_val_compare_and_swap((p), (t), (s)))

/* One instruction each, not atomic.h's compare-and-swap loops. These two give
 * locks back, and a loop's head is a place where a signal is taken (the
 * runtime's signal poll): with the lock still held, a handler that needs it
 * would wait for its own thread. */
#define a_swap a_swap
static inline int a_swap(volatile int *p, int v)
{
	return __atomic_exchange_n(p, v, __ATOMIC_SEQ_CST);
}

#define a_fetch_add a_fetch_add
static inline int a_fetch_add(volatile int *p, int v)
{
	return __atomic_fetch_add(p, v, __ATOMIC_SEQ_CST);
}
#define a_cas_p(p, t, s) (__sync_val_compare_and_swap((p), (t), (s)))
/* firebox#MG7 — a_crash() is musl's "kill this process by a fault" primitive
 * (abort()'s last resort, __stack_chk_fail, __init_tls, pthread_join on a
 * detached thread). On Linux it faults with SIGSEGV on the reference arches
 * (aarch64 and the generic arch store to NULL; x86_64 executes hlt, a #GP), and
 * a fault is FORCED: it kills even a namespace init, which ignores every
 * kill()-sent SIG_DFL signal. abort() at pid 1 dies 139 that way (MEASURED,
 * Alpine abbc135a7d39). __builtin_trap() is wasm `unreachable`, which the host
 * reports as SIGILL. A store to NULL cannot fault here, since address 0 is
 * ordinary linear memory, so the fault is an out-of-bounds load:
 * wasm32: address 0xffffffff plus offset 1 is 2^32, past the largest
 * memory32 (the effective address does not wrap), so the load always traps.
 * __builtin_trap() after it only runs if the load somehow did not trap. */
static inline void a_crash()
{
	__asm__ __volatile__("i32.const -1\n\ti32.load8_u 1\n\tdrop" ::: "memory");
	__builtin_trap();
}
#define a_crash a_crash
#define a_clz_32 __builtin_clz
#define a_clz_64 __builtin_clzll
#define a_ctz_32 __builtin_ctz
#define a_ctz_64 __builtin_ctzll
