/* SPDX-License-Identifier: BSD-2-Clause */
/* Processes: fork, copy-on-write, exec, wait, exit status, sessions. */
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <spawn.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "test.h"

static void test_fork_wait(void)
{
	int status;
	pid_t parent = getpid();
	pid_t pid = fork();

	if (pid == 0)
		_exit(getppid() == parent ? 42 : 1);
	CHECK(pid > 0, "fork returns child pid in parent");
	CHECK(waitpid(pid, &status, 0) == pid, "waitpid returns the child");
	CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 42,
	    "child sees parent's pid via getppid and exit status 42 arrives");
	CHECK(waitpid(-1, &status, 0) < 0 && errno == ECHILD,
	    "no more children: ECHILD");
}

static void test_cow(void)
{
	static int global = 1;
	char *heap = malloc(64 * 1024);
	int status;

	memset(heap, 'p', 64 * 1024);
	pid_t pid = fork();
	if (pid == 0) {
		global = 2;
		memset(heap, 'c', 64 * 1024);
		_exit(global == 2 && heap[1000] == 'c' ? 0 : 1);
	}
	waitpid(pid, &status, 0);
	CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0,
	    "child sees its own writes");
	CHECK(global == 1 && heap[1000] == 'p' && heap[65535] == 'p',
	    "parent memory unaffected by child's writes (copy-on-write)");
	free(heap);
}

static void test_exec(void)
{
	int fds[2], status;
	char buf[64] = { 0 };

	pipe(fds);
	pid_t pid = fork();
	if (pid == 0) {
		dup2(fds[1], 1);
		close(fds[0]);
		close(fds[1]);
		execl("/bin/echo", "echo", "exec", "works", (char *)NULL);
		_exit(127);
	}
	close(fds[1]);
	read(fds[0], buf, sizeof(buf) - 1);
	close(fds[0]);
	waitpid(pid, &status, 0);
	CHECK_STR(buf, "exec works\n", "execl runs /bin/echo with arguments");

	pid = fork();
	if (pid == 0) {
		execl("/nonexistent", "x", (char *)NULL);
		_exit(errno == ENOENT ? 3 : 4);
	}
	waitpid(pid, &status, 0);
	CHECK(WEXITSTATUS(status) == 3, "exec of a missing file fails with ENOENT");

	pid = fork();
	if (pid == 0) {
		execl("/etc/passwd", "x", (char *)NULL);
		_exit(errno == EACCES ? 3 : 4);
	}
	waitpid(pid, &status, 0);
	CHECK(WEXITSTATUS(status) == 3, "exec of a non-executable file: EACCES");
}

static void test_signal_exit(void)
{
	int status;
	pid_t pid = fork();

	if (pid == 0) {
		raise(SIGTERM);
		_exit(0);
	}
	waitpid(pid, &status, 0);
	CHECK(WIFSIGNALED(status) && WTERMSIG(status) == SIGTERM,
	    "death by SIGTERM is reported by WTERMSIG");

	pid = fork();
	if (pid == 0) {
		volatile int *p = NULL;
		*p = 1;
		_exit(0);
	}
	waitpid(pid, &status, 0);
	CHECK(WIFSIGNALED(status) && WTERMSIG(status) == SIGSEGV,
	    "NULL dereference raises SIGSEGV");
}

static void test_stop_continue(void)
{
	int status;
	pid_t pid = fork();

	if (pid == 0) {
		for (;;)
			pause();
	}
	kill(pid, SIGSTOP);
	CHECK(waitpid(pid, &status, WUNTRACED) == pid && WIFSTOPPED(status) &&
	    WSTOPSIG(status) == SIGSTOP, "WUNTRACED reports a stopped child");
	kill(pid, SIGCONT);
	CHECK(waitpid(pid, &status, WCONTINUED) == pid && WIFCONTINUED(status),
	    "WCONTINUED reports a continued child");
	CHECK(waitpid(pid, &status, WNOHANG) == 0,
	    "WNOHANG returns 0 for a running child");
	kill(pid, SIGKILL);
	waitpid(pid, &status, 0);
	CHECK(WIFSIGNALED(status) && WTERMSIG(status) == SIGKILL,
	    "SIGKILL terminates");
}

static void test_orphans(void)
{
	int fds[2], status;
	pid_t grandchild = 0;

	pipe(fds);
	pid_t pid = fork();
	if (pid == 0) {
		pid_t g = fork();
		if (g == 0) {
			/* Wait until our parent has gone, then report. */
			usleep(100000);
			pid_t pp = getppid();
			write(fds[1], &pp, sizeof(pp));
			_exit(0);
		}
		write(fds[1], &g, sizeof(g));
		_exit(0);
	}
	read(fds[0], &grandchild, sizeof(grandchild));
	waitpid(pid, &status, 0);
	pid_t newparent = 0;
	read(fds[0], &newparent, sizeof(newparent));
	CHECK(newparent == 1, "orphans are adopted by init (ppid %d)",
	    (int)newparent);
	close(fds[0]);
	close(fds[1]);
}

static void test_sessions(void)
{
	int status;
	pid_t pid = fork();

	if (pid == 0) {
		pid_t sid = setsid();
		int ok = sid == getpid() && getpgrp() == getpid() &&
		    getsid(0) == getpid();
		/* A session leader cannot create another session. */
		ok = ok && setsid() < 0 && errno == EPERM;
		_exit(ok ? 0 : 1);
	}
	waitpid(pid, &status, 0);
	CHECK(WEXITSTATUS(status) == 0, "setsid creates a session and group");

	pid = fork();
	if (pid == 0) {
		pause();
		_exit(0);
	}
	CHECK(setpgid(pid, pid) == 0 && getpgid(pid) == pid,
	    "parent can move child into its own process group");
	CHECK(kill(-pid, SIGTERM) == 0, "kill(-pgrp) signals the group");
	waitpid(pid, &status, 0);
	CHECK(WIFSIGNALED(status), "group member received the signal");
}

static void test_brk(void)
{
	char *a = malloc(4 << 20);

	CHECK(a != NULL, "malloc of 4 MiB succeeds");
	if (a) {
		a[0] = 1;
		a[(4 << 20) - 1] = 2;
		CHECK(a[0] == 1 && a[(4 << 20) - 1] == 2,
		    "large allocation is usable end to end");
		free(a);
	}
	void *cur = sbrk(0);
	CHECK(sbrk(4096) == cur && sbrk(0) == (char *)cur + 4096,
	    "sbrk grows the break");
	CHECK(sbrk(-4096) != (void *)-1 && sbrk(0) == cur, "sbrk shrinks it");
}

static void test_many_children(void)
{
	const int n = 20;
	int ok = 1, status;

	for (int i = 0; i < n; i++) {
		pid_t pid = fork();
		if (pid == 0)
			_exit(i);
		if (pid < 0)
			ok = 0;
	}
	int sum = 0;
	for (int i = 0; i < n; i++) {
		if (wait(&status) < 0)
			ok = 0;
		sum += WEXITSTATUS(status);
	}
	CHECK(ok && sum == n * (n - 1) / 2, "%d concurrent children reaped", n);
}

static void test_spawn(void)
{
	posix_spawn_file_actions_t fa;
	posix_spawnattr_t attr;
	char *argv[] = { "echo", "spawned", NULL };
	char *bad[] = { "no-such-program", NULL };
	extern char **environ;
	char buf[32] = "";
	int p[2], status;
	pid_t pid;

	pipe(p);
	posix_spawn_file_actions_init(&fa);
	posix_spawn_file_actions_adddup2(&fa, p[1], 1);
	posix_spawn_file_actions_addclose(&fa, p[0]);
	posix_spawnattr_init(&attr);
	posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETPGROUP);
	posix_spawnattr_setpgroup(&attr, 0);
	CHECK(posix_spawnp(&pid, "echo", &fa, &attr, argv, environ) == 0,
	    "posix_spawnp finds echo on PATH");
	close(p[1]);
	CHECK(read(p[0], buf, sizeof(buf) - 1) == 8 &&
	    strcmp(buf, "spawned\n") == 0, "file actions redirect its output");
	close(p[0]);
	CHECK(getpgid(pid) == pid, "POSIX_SPAWN_SETPGROUP makes a new group");
	CHECK(waitpid(pid, &status, 0) == pid && WIFEXITED(status) &&
	    WEXITSTATUS(status) == 0, "spawned child exits 0");
	CHECK(posix_spawnp(&pid, "no-such-program", NULL, NULL, bad,
	    environ) == ENOENT, "exec failure is returned as ENOENT");
	posix_spawn_file_actions_destroy(&fa);
}

static void test_proc_exe(void)
{
	char buf[PATH_MAX];
	ssize_t n = readlink("/proc/self/exe", buf, sizeof(buf) - 1);

	if (n >= 0)
		buf[n] = '\0';
	CHECK(n > 0 && strcmp(buf, "/test/bin/proc") == 0,
	    "/proc/self/exe names the running program");
}

int main(void)
{
	test_fork_wait();
	test_cow();
	test_exec();
	test_signal_exit();
	test_stop_continue();
	test_orphans();
	test_sessions();
	test_brk();
	test_many_children();
	test_spawn();
	test_proc_exe();
	return DONE();
}
