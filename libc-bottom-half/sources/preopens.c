//! Support for "preopens", file descriptors passed into the program from the
//! environment, with associated path prefixes, which can be used to map
//! absolute paths to capabilities with relative paths.

#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <lock.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <sysexits.h>
#include <wasi/api.h>
#include <wasi/libc-find-relpath.h>
#include <wasi/libc.h>

// firebox#QAB: the WebAssembly linear-memory page (64 KiB) — the FIXED unit of
// `memory.grow` / `memory.size`, NOT the POSIX page size. The assert below bounds
// a preopen prefix pointer against the total addressable bytes, which is
// `memory_size` (a count of 64 KiB wasm pages) times this page. It is decoupled
// from PAGESIZE (the POSIX page, 4096 since #QAB — see <__macro_PAGESIZE.h>):
// using 4096 here would compute 1/16 of the real addressable extent and spuriously
// fail the assert for a legitimately-placed preopen.
#define WASM_PAGE_SIZE ((size_t)0x10000)

/// A name and file descriptor pair.
typedef struct preopen {
    /// The path prefix associated with the file descriptor.
    const char *prefix;

    /// The file descriptor.
    __wasi_fd_t fd;
} preopen;

/// A simple growable array of `preopen`.
static preopen *preopens;
static size_t num_preopens;
static size_t preopen_capacity;

/// Access to the the above preopen must be protected in the presence of
/// threads.
#ifdef _REENTRANT
static volatile int lock[1];
#endif

#ifdef NDEBUG
#define assert_invariants() // assertions disabled
#else
static void assert_invariants(void) {
    assert(num_preopens <= preopen_capacity);
    assert(preopen_capacity == 0 || preopens != NULL);
    assert(preopen_capacity == 0 ||
           preopen_capacity * sizeof(preopen) > preopen_capacity);

    for (size_t i = 0; i < num_preopens; ++i) {
        const preopen *pre = &preopens[i];
        assert(pre->prefix != NULL);
        assert(pre->fd != (__wasi_fd_t)-1);
#ifdef __wasm__
        assert((uintptr_t)pre->prefix <
               (__uint128_t)__builtin_wasm_memory_size(0) * WASM_PAGE_SIZE);
#endif
    }
}
#endif

/// Caller holds lock. Returns 0 on success and -1 on failure.
static int resize_locked(void) {
    size_t start_capacity = 4;
    size_t old_capacity = preopen_capacity;
    size_t new_capacity = old_capacity == 0 ? start_capacity : old_capacity * 2;

    preopen *old_preopens = preopens;
    preopen *new_preopens = calloc(sizeof(preopen), new_capacity);
    if (new_preopens == NULL) {
        return -1;
    }

    memcpy(new_preopens, old_preopens, num_preopens * sizeof(preopen));
    preopens = new_preopens;
    preopen_capacity = new_capacity;
    free(old_preopens);

    assert_invariants();
    return 0;
}

// Normalize an absolute path. Removes leading `/` and leading `./`, so the
// first character is the start of a directory name. This works because our
// process always starts with a working directory of `/`. Additionally translate
// `.` to the empty string.
static const char *strip_prefixes(const char *path) {
    while (1) {
        if (path[0] == '/') {
            path++;
        } else if (path[0] == '.' && path[1] == '/') {
            path += 2;
        } else if (path[0] == '.' && path[1] == 0) {
            path++;
        } else {
            break;
        }
    }

    return path;
}

/// Register the given preopened file descriptor under the given path.
///
/// This function takes ownership of `prefix`.
static int internal_register_preopened_fd(__wasi_fd_t fd, const char *relprefix) {
    LOCK(lock);

    // Check preconditions.
    assert_invariants();
    assert(fd != AT_FDCWD);
    assert(fd != -1);
    assert(relprefix != NULL);

    if (num_preopens == preopen_capacity && resize_locked() != 0) {
        UNLOCK(lock);
        return -1;
    }

    char *prefix = strdup(strip_prefixes(relprefix));
    if (prefix == NULL) {
        UNLOCK(lock);
        return -1;
    }
    preopens[num_preopens++] = (preopen) { prefix, fd, };

    assert_invariants();
    UNLOCK(lock);
    return 0;
}

/// Are the `prefix_len` bytes pointed to by `prefix` a prefix of `path`?
static bool prefix_matches(const char *prefix, size_t prefix_len, const char *path) {
    // Allow an empty string as a prefix of any relative path.
    if (path[0] != '/' && prefix_len == 0)
        return true;

    // Check whether any bytes of the prefix differ.
    if (memcmp(path, prefix, prefix_len) != 0)
        return false;

    // Ignore trailing slashes in directory names.
    size_t i = prefix_len;
    while (i > 0 && prefix[i - 1] == '/') {
        --i;
    }

    // Match only complete path components.
    char last = path[i];
    return last == '/' || last == '\0';
}

// See the documentation in libc.h
int __wasilibc_register_preopened_fd(int fd, const char *prefix) {
    return internal_register_preopened_fd((__wasi_fd_t)fd, prefix);
}

// See the documentation in libc-find-relpath.h.
int __wasilibc_find_relpath(const char *path,
                            const char **abs_prefix,
                            char **relative_path,
                            size_t relative_path_len) {
    return __wasilibc_find_relpath_alloc(path, abs_prefix, relative_path, &relative_path_len, 0);
}

// See the documentation in libc-find-relpath.h.
int __wasilibc_find_abspath(const char *path,
                            const char **abs_prefix,
                            const char **relative_path) {
    // Strip leading `/` characters, the prefixes we're matching won't have
    // them.
    const char *search_path = path;
    while (*search_path == '/')
        search_path++;
    // Search through the preopens table. Iterate in reverse so that more
    // recently added preopens take precedence over less recently addded ones.
    size_t match_len = 0;
    int fd = -1;
    LOCK(lock);
    for (size_t i = num_preopens; i > 0; --i) {
        const preopen *pre = &preopens[i - 1];
        const char *prefix = pre->prefix;
        size_t len = strlen(prefix);

        // If we haven't had a match yet, or the candidate path is longer than
        // our current best match's path, and the candidate path is a prefix of
        // the requested path, take that as the new best path.
        if ((fd == -1 || len > match_len) &&
            prefix_matches(prefix, len, search_path))
        {
            fd = pre->fd;
            if(len) {
                // also skip the leading '/'
                match_len = len + (search_path - path);
                // and  skip '/' following the preopenned folder too
                while(path[match_len]=='/')
                    ++match_len;
            } else  // but don't remove leading '/' for root parent fd
                match_len = 0;
            *abs_prefix = prefix;
        }
    }
    UNLOCK(lock);

    if (fd == -1) {
        errno = ENOENT;
        return -1;
    }

    // The relative path is the substring after the portion that was matched.
    const char *computed = path + match_len;

    // *at syscalls don't accept empty relative paths, so use "." instead.
    if (*computed == '\0')
        computed = ".";

    *relative_path = computed;
    return fd;
}

// WebAssembly should only preopen files once
volatile int __wasilibc_populate_preopens_init __attribute__((__weak__)) = (int)0;

#ifdef __linux__
/* firebox#X60 — where this process's preopens are, after asking the host to
 * move them out of the descriptor space.
 *
 * On Linux a freshly exec'd process has 0, 1 and 2 open and nothing else: its
 * first open() returns 3, `ulimit -n 10` leaves it seven descriptors, and
 * `exec 3>&2` binds a free number. The WASI startup protocol parks the
 * preopens at 3 and up instead, which is where the legacy family's scan finds
 * them. So the linux family asks the host first: `preopen_hide` moves every
 * preopen, in table order, to a contiguous range above the hard RLIMIT_NOFILE
 * (no allocation, dup2 or F_DUPFD can reach it) and reports its first slot.
 * The scan below starts there and stops at the first EBADF, as the protocol's
 * does. An exec gives the next image the protocol's layout again, so a legacy
 * child still finds its preopens from 3, and a linux child hides them anew.
 *
 * If the host refuses, the table is where the protocol put it, and the scan
 * starts at 3 as before. LINUX FAMILY ONLY (#ifdef __linux__): the legacy
 * objects are byte-identical to the ones built without this, so no legacy
 * provider generation moves. Host: lib/wasix/src/syscalls/wasix/preopen_hide.rs
 * in the wasmer fork. */
#ifdef __wasm64__
#define FBX_PREOPEN_WASIX_V1 "wasix_64v1"
#else
#define FBX_PREOPEN_WASIX_V1 "wasix_32v1"
#endif
int32_t __imported_wasix_fbx_preopen_hide(intptr_t)
    __attribute__((__import_module__(FBX_PREOPEN_WASIX_V1), __import_name__("preopen_hide")));

static __wasi_fd_t preopen_scan_start(void) {
    __wasi_fd_t base = 3;
    if ((uint16_t)__imported_wasix_fbx_preopen_hide((intptr_t)&base) != __WASI_ERRNO_SUCCESS)
        return 3;
    return base;
}
#endif

/// This is referenced by weak reference from crt1.c and lives in the same
/// source file as `__wasilibc_find_relpath` so that it's linked in when it's
/// needed.
// Concerning the 51 -- see the comment by the constructor priority in
// libc-bottom-half/sources/environ.c.
__attribute__((constructor(51)))
static void __wasilibc_populate_preopens(void) {
    if (__wasilibc_populate_preopens_init == 0) {
        __wasilibc_populate_preopens_init = 1;

        // Skip stdin, stdout, and stderr, and count up until we reach an invalid
        // file descriptor.
#ifdef __linux__
        // firebox#X60: from where the host moved them (see preopen_scan_start).
        for (__wasi_fd_t fd = preopen_scan_start(); fd != 0; ++fd) {
#else
        for (__wasi_fd_t fd = 3; fd != 0; ++fd) {
#endif
            __wasi_prestat_t prestat;
            __wasi_errno_t ret = __wasi_fd_prestat_get(fd, &prestat);
            if (ret == __WASI_ERRNO_BADF)
                break;
            if (ret != __WASI_ERRNO_SUCCESS)
                goto oserr;
            switch (prestat.tag) {
            case __WASI_PREOPENTYPE_DIR: {
                char *prefix = malloc(prestat.u.dir.pr_name_len + 1);
                if (prefix == NULL)
                    goto software;

                // TODO: Remove the cast on `path` once the witx is updated with
                // char8 support.
                ret = __wasi_fd_prestat_dir_name(fd, (uint8_t *)prefix,
                                                prestat.u.dir.pr_name_len);
                if (ret != __WASI_ERRNO_SUCCESS)
                    goto oserr;
                prefix[prestat.u.dir.pr_name_len] = '\0';

                if (internal_register_preopened_fd(fd, prefix) != 0)
                    goto software;
                free(prefix);

                break;
            }
            default:
                break;
            }
        }
    }

    return;
oserr:
    _Exit(EX_OSERR);
software:
    _Exit(EX_SOFTWARE);
}
