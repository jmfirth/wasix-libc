#ifndef FBX_HOST_NOTE_H
#define FBX_HOST_NOTE_H

/* What the host needs to know of a thread's signals at fork and exec and can't
 * find by itself (firebox#WP1, firebox#A70). The caller has it on its stack for
 * the length of the host call.
 *
 * It hangs in struct pthread's `result`, which nothing uses before the thread
 * ends: the struct's size and layout must stay as they are (firebox_held_locks).
 * The end of __fbx_handler_set tells the host where. An older host doesn't look. */
#include <stddef.h>
#include <stdint.h>
#include <signal.h>

#define FBX_HOST_NOTE_MAGIC 0x314e4246u /* "FBN1" */
#define FBX_NOTE_MASK    1u
#define FBX_NOTE_PENDING 2u
#define FBX_NOTE_TARGET  4u /* with PENDING: self and ent_to are there */

/* All sizes are the same at both widths. */
struct __fbx_host_note {
	uint32_t magic;
	uint32_t what;
	uint32_t mask[2];    /* blocked by the program, without what libc blocks */

	/* For exec: where the pending signals are described. Addresses and not
	 * copies, because until the exec takes effect the host hands signals over
	 * and other threads send and take them. The host reads all this once they
	 * have left. The sets themselves it finds without us: __wasm_pending_sigs
	 * and struct pthread's pending_sigs, except a vfork child's own. */
	uint64_t own_set;
	/* A standard signal's record and whether there is one, both by signal
	 * number; with a full_stride of 0, one word with a bit for each. */
	uint64_t std, std_full;
	/* The realtime signals' rings of rt_depth records from rt_first on. */
	uint64_t rt, rt_head, rt_count;
	/* A vfork child has one list for them: the signal, then its record. */
	uint64_t list, list_count;
	/* The timers: whether an expiry is on its way, and on which signal. */
	uint64_t timers;
	uint32_t std_stride, std_full_stride;
	uint32_t rt_first, rt_signals, rt_stride, rt_depth;
	/* A record: the value (a pointer's width), then code, pid and uid as int. */
	uint32_t ent_size;
	uint32_t list_stride, list_ent;
	uint32_t timer_count, timer_stride, timer_signo, timer_notify, timer_state;
	/* firebox#282: at ent_to in a ring's record is a pointer, 0 for a signal
	 * sent to the process, or the thread it was sent to. Of those only the
	 * calling thread's, which is self, outlive the exec. */
	uint64_t self;
	uint32_t ent_to;

	/* A handler that runs inside the call may fork. */
	void *outer;
};

_Static_assert(offsetof(struct __fbx_host_note, own_set) == 16
	&& offsetof(struct __fbx_host_note, std_stride) == 88
	&& offsetof(struct __fbx_host_note, timer_state) == 140
	&& offsetof(struct __fbx_host_note, self) == 144
	&& offsetof(struct __fbx_host_note, ent_to) == 152, "the host reads this");

hidden void __fbx_note_mask(struct __fbx_host_note *, const sigset_t *);
hidden void __fbx_note_pending(struct __fbx_host_note *);
hidden void __fbx_note_done(struct __fbx_host_note *);
/* timer_create.c, if the program has timers. */
hidden void __fbx_note_timers(struct __fbx_host_note *);

#endif
