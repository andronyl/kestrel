/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * init: process 1.
 *
 * Runs /etc/rc if present, then keeps a login shell alive on the console,
 * and reaps orphaned processes in the meantime.
 */
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#define CONSOLE		"/dev/console"
#define RC		"/etc/rc"
#define SHELL		"/bin/sh"

/*
 * init itself opens the console with O_NOCTTY: as a session leader it
 * would otherwise take the console as its controlling terminal, leaving
 * none for the shells it starts.
 */
static void open_console(int flags)
{
	int fd = open(CONSOLE, O_RDWR | flags);

	if (fd < 0)
		_exit(1);
	if (fd != 0) {
		dup2(fd, 0);
		close(fd);
	}
	dup2(0, 1);
	dup2(0, 2);
}

/*
 * Start a program in its own session with the console as its controlling
 * terminal.  Returns the child's pid.
 */
static pid_t spawn(char *const argv[])
{
	pid_t pid = fork();

	if (pid < 0) {
		perror("init: fork");
		return -1;
	}
	if (pid == 0) {
		struct sigaction dfl = { .sa_handler = SIG_DFL };
		for (int sig = 1; sig < NSIG; sig++)
			sigaction(sig, &dfl, NULL);
		setsid();
		close(0);
		close(1);
		close(2);
		open_console(0);	/* acquires the controlling terminal */
		execve(argv[0], argv, environ);
		fprintf(stderr, "init: %s: %s\n", argv[0], strerror(errno));
		_exit(127);
	}
	return pid;
}

static int wait_for(pid_t pid)
{
	int status;
	pid_t r;

	/* Reap any orphans we inherit while waiting. */
	while ((r = wait(&status)) != pid)
		if (r < 0 && errno == ECHILD)
			return -1;
	return status;
}

int main(void)
{
	struct sigaction ign = { .sa_handler = SIG_IGN };

	if (getpid() != 1) {
		fprintf(stderr, "init: must be process 1\n");
		return 1;
	}

	setsid();
	open_console(O_NOCTTY);
	sigaction(SIGINT, &ign, NULL);
	sigaction(SIGQUIT, &ign, NULL);
	sigaction(SIGTSTP, &ign, NULL);
	sigaction(SIGHUP, &ign, NULL);

	setenv("PATH", "/bin:/sbin", 1);
	setenv("HOME", "/root", 1);
	setenv("SHELL", SHELL, 1);
	setenv("TERM", "vt100", 1);
	setenv("USER", "root", 1);
	setenv("LOGNAME", "root", 1);

	if (access(RC, R_OK) == 0) {
		char *rc[] = { SHELL, RC, NULL };
		pid_t pid = spawn(rc);
		if (pid > 0)
			wait_for(pid);
	}

	for (;;) {
		char *sh[] = { SHELL, "-l", NULL };
		pid_t pid = spawn(sh);
		if (pid < 0) {
			sleep(1);
			continue;
		}
		int status = wait_for(pid);
		if (WIFSIGNALED(status))
			printf("init: shell killed by signal %d; restarting\n",
			    WTERMSIG(status));
		else
			printf("\n");
	}
}
