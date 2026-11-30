/* SPDX-License-Identifier: BSD-2-Clause */
/* Pseudo-terminals: the POSIX interface, and openpty/forkpty. */
#include <errno.h>
#include <fcntl.h>
#include <pty.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

#define TIOCGPTN	0x80045430
#define TIOCSPTLCK	0x40045431

int posix_openpt(int flags)
{
	return open("/dev/ptmx", flags);
}

/* The slave already belongs to whoever opened the master. */
int grantpt(int fd)
{
	int n;

	return ioctl(fd, TIOCGPTN, &n) < 0 ? -1 : 0;
}

int unlockpt(int fd)
{
	int lock = 0;

	return ioctl(fd, TIOCSPTLCK, &lock);
}

int ptsname_r(int fd, char *buf, size_t size)
{
	int n;

	if (ioctl(fd, TIOCGPTN, &n) < 0)
		return errno == EINVAL ? ENOTTY : errno;
	if ((size_t)snprintf(buf, size, "/dev/pts/%d", n) >= size)
		return ERANGE;
	return 0;
}

char *ptsname(int fd)
{
	static char name[32];
	int err = ptsname_r(fd, name, sizeof(name));

	if (err) {
		errno = err;
		return NULL;
	}
	return name;
}

int openpty(int *master, int *slave, char *name,
    const struct termios *termp, const struct winsize *winp)
{
	char path[32];
	int m, s;

	if ((m = posix_openpt(O_RDWR | O_NOCTTY)) < 0)
		return -1;
	if (grantpt(m) < 0 || unlockpt(m) < 0 ||
	    ptsname_r(m, path, sizeof(path)) != 0 ||
	    (s = open(path, O_RDWR | O_NOCTTY)) < 0) {
		close(m);
		return -1;
	}
	if (termp)
		tcsetattr(s, TCSANOW, termp);
	if (winp)
		ioctl(s, TIOCSWINSZ, winp);
	if (name)
		strcpy(name, path);
	*master = m;
	*slave = s;
	return 0;
}

/* Make fd the controlling terminal and standard streams of a new session. */
int login_tty(int fd)
{
	setsid();
	if (ioctl(fd, TIOCSCTTY, 0) < 0)
		return -1;
	dup2(fd, 0);
	dup2(fd, 1);
	dup2(fd, 2);
	if (fd > 2)
		close(fd);
	return 0;
}

pid_t forkpty(int *master, char *name, const struct termios *termp,
    const struct winsize *winp)
{
	int m, s;
	pid_t pid;

	if (openpty(&m, &s, name, termp, winp) < 0)
		return -1;
	if ((pid = fork()) < 0) {
		close(m);
		close(s);
		return -1;
	}
	if (pid == 0) {
		close(m);
		if (login_tty(s) < 0)
			_exit(1);
		return 0;
	}
	close(s);
	*master = m;
	return pid;
}
