/*
 * firebox#S7K: recvmmsg(2) as one recvmsg() per message, the shape of musl's
 * sendmmsg (the provider's recvmsg is where the msghdr is translated).
 * Linux's semantics, kept: MSG_WAITFORONE turns on MSG_DONTWAIT after the
 * first message; the timeout is checked only after each message arrives
 * (recvmmsg(2) BUGS), so it never interrupts a blocking receive; a failure
 * after at least one message ends the call with the count, and the error is
 * reported only if none arrived.
 */
#define _GNU_SOURCE
#include <sys/socket.h>
#include <limits.h>
#include <errno.h>
#include <time.h>

int recvmmsg(int fd, struct mmsghdr *msgvec, unsigned int vlen, unsigned int flags, struct timespec *timeout)
{
	struct timespec end;
	if (timeout) {
		if (timeout->tv_sec < 0 || timeout->tv_nsec < 0 || timeout->tv_nsec >= 1000000000L) {
			errno = EINVAL;
			return -1;
		}
		clock_gettime(CLOCK_MONOTONIC, &end);
		end.tv_sec += timeout->tv_sec;
		end.tv_nsec += timeout->tv_nsec;
		if (end.tv_nsec >= 1000000000L) {
			end.tv_sec++;
			end.tv_nsec -= 1000000000L;
		}
	}
	if (vlen > IOV_MAX) vlen = IOV_MAX;
	unsigned i, f = flags & ~MSG_WAITFORONE;
	for (i = 0; i < vlen; i++) {
		ssize_t r = recvmsg(fd, &msgvec[i].msg_hdr, f);
		if (r < 0) break;
		msgvec[i].msg_len = r;
		if (flags & MSG_WAITFORONE) f |= MSG_DONTWAIT;
		if (timeout) {
			struct timespec now;
			clock_gettime(CLOCK_MONOTONIC, &now);
			if (now.tv_sec > end.tv_sec || (now.tv_sec == end.tv_sec && now.tv_nsec >= end.tv_nsec)) {
				i++;
				break;
			}
		}
	}
	return i ? (int)i : -1;
}
