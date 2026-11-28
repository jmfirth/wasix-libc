#ifndef FBX_FORK_H
#define FBX_FORK_H
/* firebox#B16 L4b: the legacy headers declare firebox's fork core as
 * `_Fork(int copy_mem)` and export `_fork_internal(int)`. In the linux family
 * `_Fork` is Linux's public `pid_t _Fork(void)` (musl's <unistd.h>) and
 * `_fork_internal` would be a name in the program's namespace, so the core
 * takes reserved names here; _Fork.c defines the public `_Fork(void)` as the
 * full-copy fork. Include after <unistd.h>. */
#ifdef __linux__
#include <sys/types.h>
#define _Fork __fbx_Fork
#define _fork_internal __fbx_fork_internal
pid_t __fbx_Fork(int copy_mem);
pid_t __fbx_fork_internal(int copy_mem);
#endif
#endif
