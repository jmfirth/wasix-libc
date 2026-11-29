/*
 * firebox#S7K: res_init(3), musl 1.2.6 src/network/res_init.c verbatim.
 * musl's resolver reads /etc/resolv.conf on every lookup, so there is no
 * state to (re)initialize and success is the truth.
 */
#include <resolv.h>

int res_init()
{
	return 0;
}
