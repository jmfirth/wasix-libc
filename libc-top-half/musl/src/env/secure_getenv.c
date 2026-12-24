#define _GNU_SOURCE
#include <stdlib.h>
#include "libc.h"

char *secure_getenv(const char *name)
{
#ifdef __wasilibc_unmodified_upstream // no setuid programs: libc.h has no `secure`
	return libc.secure ? NULL : getenv(name);
#else
    return getenv(name);
#endif
}
