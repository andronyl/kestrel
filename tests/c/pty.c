/* SPDX-License-Identifier: BSD-2-Clause */
/* Pseudo-terminals, and the shm_open directory. */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pty.h>
#include <signal.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

#include "test.h"

/* Read from the master until want appears or a second passes. */
static int expect(int m, const char *want)
{
	static char buf[4096];
	size_t len = 0;

	for (;;) {
		struct pollfd p = { m, POLLIN, 0 };
		if (poll(&p, 1, 1000) <= 0)
			return 0;
		ssize_t n = read(m, buf + len, sizeof(buf) - 1 - len);
		if (n <= 0)
			return 0;
		len += n;
		buf[len] = '\0';
		if (strstr(buf, want))
			return 1;
	}
}

static void test_basics(void)
{
	int m = posix_openpt(O_RDWR | O_NOCTTY);
	char *name, buf[64];

	CHECK(m >= 0, "posix_openpt");
	name = ptsname(m);
	CHECK(name && strncmp(name, "/dev/pts/", 9) == 0, "ptsname: %s",
	    name ? name : "(null)");
	CHECK(open(name, O_RDWR | O_NOCTTY) < 0, "the slave starts locked");
	CHECK(grantpt(m) == 0 && unlockpt(m) == 0, "grantpt, unlockpt");
	int s = open(name, O_RDWR | O_NOCTTY);
	CHECK(s >= 0 && isatty(s), "the slave opens and is a terminal");
	CHECK(strcmp(ttyname(s), name) == 0, "ttyname names it");

	write(s, "out\n", 4);
	CHECK(read(m, buf, sizeof(buf)) == 5 && memcmp(buf, "out\r\n", 5) == 0,
	    "slave output reaches the master with ONLCR");
	write(m, "in\n", 3);
	CHECK(read(s, buf, sizeof(buf)) == 3 && memcmp(buf, "in\n", 3) == 0,
	    "master writes are the slave's input");
	CHECK(read(m, buf, sizeof(buf)) == 4 && memcmp(buf, "in\r\n", 4) == 0,
	    "and are echoed");

	struct winsize ws = { 40, 120, 0, 0 }, got;
	CHECK(ioctl(m, TIOCSWINSZ, &ws) == 0 && ioctl(s, TIOCGWINSZ, &got) == 0 &&
	    got.ws_row == 40 && got.ws_col == 120, "window size via the master");

	struct stat st;
	CHECK(stat("/dev/pts", &st) == 0 && S_ISDIR(st.st_mode) &&
	    stat(name, &st) == 0 && S_ISCHR(st.st_mode), "/dev/pts lists it");

	close(s);
	CHECK(read(m, buf, sizeof(buf)) < 0 && errno == EIO,
	    "closing the slave: the master reads EIO");
	close(m);
	CHECK(stat(name, &st) < 0, "closing both removes it");
}

static void test_session(void)
{
	int m;
	pid_t pid = forkpty(&m, NULL, NULL, NULL);

	if (pid == 0) {
		execl("/bin/sh", "sh", "-i", (char *)NULL);
		_exit(127);
	}
	CHECK(pid > 0, "forkpty runs a shell");
	write(m, "echo $((6*7))\n", 14);
	CHECK(expect(m, "42"), "the shell answers through the pty");
	write(m, "sleep 30\n", 9);
	usleep(200000);
	write(m, "\003", 1);		/* ^C */
	write(m, "echo status=$?\n", 15);
	CHECK(expect(m, "status=130"), "^C on the master interrupts the job");

	close(m);			/* hang up */
	int status;
	CHECK(waitpid(pid, &status, 0) == pid, "closing the master ends the session");
}

/* The way terminal emulators set up a child: open the slave, then claim it. */
static void test_ctty(void)
{
	int m = posix_openpt(O_RDWR | O_NOCTTY), status;
	pid_t pid;

	grantpt(m);
	unlockpt(m);
	pid = fork();
	if (pid == 0) {
		setsid();
		int s = open(ptsname(m), O_RDWR);
		_exit(s >= 0 && ioctl(s, TIOCSCTTY, 0) == 0 &&
		    tcgetsid(s) == getpid() ? 0 : 1);
	}
	waitpid(pid, &status, 0);
	CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0,
	    "TIOCSCTTY on the terminal open already made controlling");
	close(m);
}

/* ^S holds the terminal's output, ^Q lets it go; tcflow does the same. */
static void test_flow(void)
{
	int m, s;

	if (openpty(&m, &s, NULL, NULL, NULL) < 0) {
		CHECK(0, "openpty");
		return;
	}
	fcntl(s, F_SETFL, O_NONBLOCK);
	write(m, "\023", 1);			/* ^S */
	usleep(10000);
	CHECK(write(s, "x", 1) < 0 && errno == EAGAIN,
	    "^S stops output");
	write(m, "\021", 1);			/* ^Q */
	usleep(10000);
	CHECK(write(s, "y", 1) == 1, "^Q starts it again");
	tcflow(s, TCOOFF);
	CHECK(write(s, "z", 1) < 0 && errno == EAGAIN, "tcflow(TCOOFF)");
	tcflow(s, TCOON);
	CHECK(write(s, "z", 1) == 1, "tcflow(TCOON)");
	close(s);
	close(m);
}

static void test_shm(void)
{
	int fd = shm_open("/kestrel-test", O_RDWR | O_CREAT | O_EXCL, 0600);

	CHECK(fd >= 0 && ftruncate(fd, 4096) == 0, "shm_open creates an object");
	int *p = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	*p = 1234;
	int fd2 = shm_open("/kestrel-test", O_RDONLY, 0);
	int *q = mmap(NULL, 4096, PROT_READ, MAP_SHARED, fd2, 0);
	CHECK(q != MAP_FAILED && *q == 1234, "a second mapping shares it");
	CHECK(shm_unlink("/kestrel-test") == 0 &&
	    shm_open("/kestrel-test", O_RDONLY, 0) < 0, "shm_unlink");
	CHECK(shm_open("no-slash", O_RDONLY, 0) < 0 && errno == EINVAL,
	    "names start with a slash");
}

int main(void)
{
	test_basics();
	test_session();
	test_ctty();
	test_flow();
	test_shm();
	return DONE();
}
