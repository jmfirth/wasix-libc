#include <spawn.h>
#include <stdlib.h>
#include <errno.h>
#include "fdop.h"

int posix_spawn_file_actions_addclosefrom_np(posix_spawn_file_actions_t *fa, int fd)
{
	if (fd < 0) return EBADF;
	struct fdop *op = calloc(1, sizeof *op);
	if (!op) return ENOMEM;
	op->cmd = FDOP_CLOSEFROM;
	op->fd = fd;
	if ((op->next = fa->__actions)) op->next->prev = op;
	fa->__actions = op;
	return 0;
}
