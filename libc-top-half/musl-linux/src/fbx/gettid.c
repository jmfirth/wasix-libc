/*
 * firebox#B16 L5f: gettid(2).
 *
 * The host already numbers threads the Linux way: a process's main thread has
 * TID == PID, and every other thread takes its id from the generator that
 * hands out PIDs, so a TID never names another process (wasmer
 * WasiProcess::new_thread). The import reports that id unchanged. musl's own
 * self->tid cannot serve: the shared thread code keeps a lock sentinel there
 * for the main thread.
 */
#define _GNU_SOURCE
#include <unistd.h>
#include <wasi/api.h>

pid_t gettid(void)
{
	__wasi_tid_t tid = 0;
	/* thread_id only writes its out-pointer, which is this frame's; it has
	 * no failure Linux could report, and gettid(2) has none either. */
	(void)__wasi_thread_id(&tid);
	return tid;
}
