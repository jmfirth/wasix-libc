#include "libc.h"

/* #2BB: static programs can link fork without libwasi-emulated-mman.a.
 * When mmap is linked, its strong definitions replace all three defaults.
 * Keep these in a separate archive member so the shared provider link can
 * omit them. A provider must never satisfy its own calls with no-ops when
 * the mapping registry belongs to another module. */
#ifndef __wasilibc_unmodified_upstream
static int __fbx_no_mman_fork_lock(void) { return 0; }
static void __fbx_no_mman_fork_unlock(void) { }
weak_alias(__fbx_no_mman_fork_lock, __wasix_mman_fork_lock);
weak_alias(__fbx_no_mman_fork_unlock, __wasix_mman_fork_unlock);
static void __fbx_no_mman_fork_child(void) { }
weak_alias(__fbx_no_mman_fork_child, __wasix_mman_fork_child);
#endif
