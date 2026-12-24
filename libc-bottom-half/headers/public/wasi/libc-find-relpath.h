#ifndef __wasi_libc_find_relpath_h
#define __wasi_libc_find_relpath_h

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The directory argument with which a path import looks up `path`, and the name
 * to pass with it, which is stored in `*relative_path`.
 *
 * In WASIX the host has the current directory and the root, so the name is
 * `path` unchanged, `*abs_prefix` is the empty string, and the result is not a
 * file descriptor: only a path import takes it.
 *
 * The `relative_path` argument must be a pointer to a buffer valid  for
 * `relative_path_len` bytes.
 *
 * Returns -1 on failure. Errno is set to either:
 *
 *  * ENOENT - `path` is empty.
 *  * ERANGE - the `relative_path` buffer is too small to hold the path.
 */
int __wasilibc_find_relpath(const char *path,
                            const char **__restrict__ abs_prefix,
                            char **relative_path,
                            size_t relative_path_len);

/**
 * Look up the given `path`, which is interpreted as absolute, in the preopened
 * directory map. If a suitable entry is found, then the file descriptor for
 * that entry is returned. Additionally the relative portion of the path to
 * where the fd is opened is returned through `relative_path`, the absolute
 * prefix which was matched is stored to `abs_prefix`, and `relative_path` may
 * be an interior pointer to the `abspath` string.
 *
 * The `abs_prefix` returned string will not contain a leading `/`. Note that
 * this may be the empty string. Additionally the returned `relative_path` will
 * not contain a leading `/`. The `relative_path` return will not return an
 * empty string, it will return `"."` instead if it would otherwise do so.
 *
 * Returns -1 on failure. Errno is set to either:
 *
 *  * ENOMEM - failed to allocate memory for internal routines.
 *  * ENOENT - the `path` could not be found relative to any preopened dir.
 */
int __wasilibc_find_abspath(const char *abspath,
                            const char **__restrict__ abs_prefix,
                            const char **__restrict__ relative_path);

/**
 * Same as `__wasilibc_find_relpath`, except that this function will interpret
 * `relative` as a malloc'd buffer that will be `realloc`'d to the appropriate
 * size to contain the path (ENOMEM if that fails).
 *
 * See documentation on `__wasilibc_find_relpath` for more information.
 */
int __wasilibc_find_relpath_alloc(
    const char *path,
    const char **abs,
    char **relative,
    size_t *relative_len,
    int can_realloc
);

#ifdef __cplusplus
}
#endif

#endif
