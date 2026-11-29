/*
 * firebox#B16 L5 (#R5H): the glibc <execinfo.h> API. A wasm program cannot
 * walk its own call stack (the stack is the engine's), and the host frame
 * capture import is not ruled on (PLAN r3, decision 4), so backtrace()
 * captures 0 frames: legal, and honest, since it claims no frames rather than
 * wrong ones. backtrace_symbols formats whatever addresses it is handed as
 * glibc does for an address it cannot name, "[0x...]", in one free()-able
 * block; backtrace_symbols_fd writes the same lines.
 */
#include <execinfo.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int backtrace(void **buffer, int size)
{
	return 0;
}

char **backtrace_symbols(void *const *buffer, int size)
{
	if (size < 0) size = 0;
	size_t each = 2 + 2 + 2 * sizeof(void *) + 1;
	char **v = malloc(size * sizeof(char *) + size * each + 1);
	if (!v) return 0;
	char *s = (char *)(v + size);
	for (int i = 0; i < size; i++) {
		v[i] = s;
		s += snprintf(s, each, "[%p]", buffer[i]) + 1;
	}
	return v;
}

void backtrace_symbols_fd(void *const *buffer, int size, int fd)
{
	char line[2 + 2 + 2 * sizeof(void *) + 2];
	for (int i = 0; i < size; i++) {
		int n = snprintf(line, sizeof line, "[%p]\n", buffer[i]);
		if (write(fd, line, n) < 0) return;
	}
}
