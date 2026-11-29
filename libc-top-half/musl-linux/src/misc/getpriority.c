/*
 * firebox#B16 L5 (#R5H): process priorities.
 *
 * The host schedules every Firebox process at one priority and has no import
 * to change it, so every existing process's nice value is 0, which is what
 * getpriority reports. The target must exist: the PRIO_PROCESS and PRIO_PGRP
 * cases ask kill(who, 0) / kill(-who, 0) (EPERM from kill still means it
 * exists), and PRIO_USER knows only the caller's own uid; a missing target
 * is ESRCH and an unknown `which` EINVAL, as on Linux.
 *
 * setpriority to 0, after the same checks, is the true no-op it is (the
 * value is clamped to [-20, 19] first, as Linux does). Any other value needs
 * a host priority (class 4) and fails ENOSYS rather than claiming a change
 * nobody made. nice() is musl's, over these.
 */
#include <sys/resource.h>
#include <signal.h>
#include <unistd.h>
#include <errno.h>

static int target(int which, id_t who)
{
	int r;
	switch (which) {
	case PRIO_PROCESS:
		if (!who || (pid_t)who == getpid()) return 0;
		r = kill((pid_t)who, 0);
		break;
	case PRIO_PGRP:
		if (!who || (pid_t)who == getpgrp()) return 0;
		r = kill(-(pid_t)who, 0);
		break;
	case PRIO_USER:
		if (!who || (uid_t)who == getuid()) return 0;
		errno = ESRCH;
		return -1;
	default:
		errno = EINVAL;
		return -1;
	}
	if (r && errno == EPERM) return 0;
	if (r && errno != ESRCH) errno = ESRCH;
	return r;
}

int getpriority(int which, id_t who)
{
	if (target(which, who)) return -1;
	return 0;
}

int setpriority(int which, id_t who, int prio)
{
	if (target(which, who)) return -1;
	if (prio > 19) prio = 19;
	if (prio < -20) prio = -20;
	if (prio == 0) return 0;
	errno = ENOSYS;
	return -1;
}
