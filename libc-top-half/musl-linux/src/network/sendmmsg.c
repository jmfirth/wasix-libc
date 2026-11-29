/*
 * firebox#S7K: sendmmsg(2), as musl 1.2.6 builds it on 64-bit arches: one
 * sendmsg() per message (the provider's sendmsg is where the msghdr is
 * translated), stopping at the first failure, which is reported only if no
 * message was sent. musl 1.2.6 src/network/sendmmsg.c, the LONG_MAX > INT_MAX
 * arm, unchanged but for the condition.
 */
#define _GNU_SOURCE
#include <sys/socket.h>
#include <limits.h>
#include <errno.h>

int sendmmsg(int fd, struct mmsghdr *msgvec, unsigned int vlen, unsigned int flags)
{
	unsigned i;
	if (vlen > IOV_MAX) vlen = IOV_MAX; /* This matches the kernel. */
	if (!vlen) return 0;
	for (i=0; i<vlen; i++) {
		/* As an unfortunate inconsistency, the sendmmsg API uses
		 * unsigned int for the resulting msg_len, despite sendmsg
		 * returning ssize_t. However Linux limits the total bytes
		 * sent by sendmsg to INT_MAX, so the assignment is safe. */
		ssize_t r = sendmsg(fd, &msgvec[i].msg_hdr, flags);
		if (r < 0) goto error;
		msgvec[i].msg_len = r;
	}
error:
	return i ? i : -1;
}
