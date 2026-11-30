/*
 * firebox#S7K: dl_iterate_phdr(3). This libc does not see the modules the
 * loader placed before _start, and no host import lists them (firebox#HYF),
 * so it reports what it can state truthfully: the main program, at load
 * address 0, with no program headers (a wasm module has none; an unwinder
 * or symbolizer that looks for a PT_LOAD containing an address finds
 * nothing, and falls back as it does for an address outside every object).
 * The shared objects, this libc's provider among them, are missing from the
 * walk until #HYF gives the host's list; the counters say so to a caller
 * that caches the walk: dlpi_adds counts only the main program.
 *
 * Defined rather than absent because Rust's std (backtrace-rs) and libgcc's
 * unwinder link it on Linux, and a missing symbol fails their link, not
 * their run.
 */
#define _GNU_SOURCE
#include <link.h>

int dl_iterate_phdr(int (*callback)(struct dl_phdr_info *info, size_t size, void *data), void *data)
{
	struct dl_phdr_info info = {
		.dlpi_addr = 0,
		.dlpi_name = "",
		.dlpi_phdr = 0,
		.dlpi_phnum = 0,
		.dlpi_adds = 1,
		.dlpi_subs = 0,
		.dlpi_tls_modid = 0,
		.dlpi_tls_data = 0,
	};
	return callback(&info, sizeof info, data);
}
