/* SPDX-License-Identifier: BSD-2-Clause */
#include <errno.h>
#include <fcntl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/time.h>
#include <unistd.h>

#include "internal.h"

int getrlimit(int resource, struct rlimit *rl)
{
	return __SC2(getrlimit, resource, rl);
}

int setrlimit(int resource, const struct rlimit *rl)
{
	return __SC2(setrlimit, resource, rl);
}

int getrusage(int who, struct rusage *ru)
{
	return __SC2(getrusage, who, ru);
}

/* The scheduler has no priorities: every process runs at nice 0. */
int getpriority(int which, id_t who)
{
	(void)which, (void)who;
	errno = 0;
	return 0;
}

int setpriority(int which, id_t who, int prio)
{
	(void)which, (void)who;
	if (prio < 0 && geteuid() != 0) {
		errno = EACCES;
		return -1;
	}
	return 0;
}

int nice(int incr)
{
	if (incr < 0 && geteuid() != 0) {
		errno = EPERM;
		return -1;
	}
	return 0;
}

int setreuid(uid_t ruid, uid_t euid) { return __SC2(setreuid, ruid, euid); }
int setregid(gid_t rgid, gid_t egid) { return __SC2(setregid, rgid, egid); }
int seteuid(uid_t uid) { return setreuid(-1, uid); }
int setegid(gid_t gid) { return setregid(-1, gid); }

int lockf(int fd, int cmd, off_t len)
{
	struct flock fl = {
		.l_whence = SEEK_CUR, .l_start = 0, .l_len = len,
	};

	switch (cmd) {
	case F_ULOCK:
		fl.l_type = F_UNLCK;
		return fcntl(fd, F_SETLK, &fl);
	case F_LOCK:
		fl.l_type = F_WRLCK;
		return fcntl(fd, F_SETLKW, &fl);
	case F_TLOCK:
		fl.l_type = F_WRLCK;
		return fcntl(fd, F_SETLK, &fl);
	case F_TEST:
		fl.l_type = F_WRLCK;
		if (fcntl(fd, F_GETLK, &fl) < 0)
			return -1;
		if (fl.l_type == F_UNLCK || fl.l_pid == getpid())
			return 0;
		errno = EACCES;
		return -1;
	default:
		errno = EINVAL;
		return -1;
	}
}

int utimes(const char *path, const struct timeval tv[2])
{
	struct timespec ts[2];

	if (!tv)
		return utimensat(AT_FDCWD, path, NULL, 0);
	for (int i = 0; i < 2; i++) {
		ts[i].tv_sec = tv[i].tv_sec;
		ts[i].tv_nsec = tv[i].tv_usec * 1000;
		ts[i].__reserved = 0;
	}
	return utimensat(AT_FDCWD, path, ts, 0);
}

int statvfs(const char *restrict path, struct statvfs *restrict buf)
{
	return __SC2(statvfs, path, buf);
}

int fstatvfs(int fd, struct statvfs *buf)
{
	return __SC2(fstatvfs, fd, buf);
}
