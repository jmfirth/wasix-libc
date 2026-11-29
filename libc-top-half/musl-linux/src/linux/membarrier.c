/*
 * firebox#B16 L5 (#R5H): wasm gives a thread no way to make the process's
 * other threads execute a barrier, so no membarrier command can be honoured.
 * This fails as a kernel without CONFIG_MEMBARRIER does, ENOSYS for every
 * command including MEMBARRIER_CMD_QUERY; liburcu, the .NET and Java runtimes
 * take their fallback on exactly this.
 */
#include <sys/membarrier.h>
#include <errno.h>

int membarrier(int cmd, int flags)
{
	errno = ENOSYS;
	return -1;
}
