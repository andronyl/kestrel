/* SPDX-License-Identifier: BSD-2-Clause */
/* Pipes and FIFOs. */
#include <fcntl.h>
#include <signal.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "test.h"

static void test_basic(void)
{
	int fds[2];
	char buf[16];

	CHECK(pipe(fds) == 0, "pipe");
	CHECK(write(fds[1], "abc", 3) == 3 && read(fds[0], buf, 16) == 3 &&
	    memcmp(buf, "abc", 3) == 0, "data flows through");
	close(fds[1]);
	CHECK(read(fds[0], buf, 16) == 0, "EOF once all writers are gone");
	close(fds[0]);

	struct stat st;
	pipe(fds);
	CHECK(fstat(fds[0], &st) == 0 && S_ISFIFO(st.st_mode), "fstat: S_IFIFO");
	CHECK(lseek(fds[0], 0, SEEK_SET) < 0 && errno == ESPIPE,
	    "lseek on a pipe: ESPIPE");
	fcntl(fds[0], F_SETFL, O_NONBLOCK);
	CHECK(read(fds[0], buf, 1) < 0 && errno == EAGAIN,
	    "non-blocking read of an empty pipe: EAGAIN");
	close(fds[0]);

	signal(SIGPIPE, SIG_IGN);
	CHECK(write(fds[1], "x", 1) < 0 && errno == EPIPE,
	    "write with no readers: EPIPE");
	close(fds[1]);
	signal(SIGPIPE, SIG_DFL);

	int status;
	pipe(fds);
	pid_t pid = fork();
	if (pid == 0) {
		close(fds[0]);
		write(fds[1], "x", 1);
		_exit(0);
	}
	close(fds[0]);
	close(fds[1]);
	waitpid(pid, &status, 0);
	CHECK(WIFSIGNALED(status) && WTERMSIG(status) == SIGPIPE,
	    "SIGPIPE kills a writer with no readers");
}

static void test_large_transfer(void)
{
	int fds[2], status;
	const size_t total = 256 * 1024;

	pipe(fds);
	pid_t pid = fork();
	if (pid == 0) {
		close(fds[0]);
		char buf[1000];
		for (size_t sent = 0; sent < total;) {
			size_t n = total - sent < sizeof(buf) ? total - sent :
			    sizeof(buf);
			for (size_t i = 0; i < n; i++)
				buf[i] = (char)(sent + i);
			write(fds[1], buf, n);
			sent += n;
		}
		_exit(0);
	}
	close(fds[1]);
	size_t got = 0;
	int ok = 1;
	char buf[777];
	ssize_t n;
	while ((n = read(fds[0], buf, sizeof(buf))) > 0) {
		for (ssize_t i = 0; i < n; i++)
			if (buf[i] != (char)(got + i))
				ok = 0;
		got += n;
	}
	close(fds[0]);
	waitpid(pid, &status, 0);
	CHECK(ok && got == total, "256 KiB through a pipe intact (%zu bytes)",
	    got);
}

static void test_atomic(void)
{
	int fds[2];
	const int writers = 4, per = 50, size = 512;

	pipe(fds);
	for (int w = 0; w < writers; w++) {
		if (fork() == 0) {
			char buf[512];
			close(fds[0]);
			memset(buf, 'A' + w, size);
			for (int i = 0; i < per; i++)
				write(fds[1], buf, size);
			_exit(0);
		}
	}
	close(fds[1]);
	char rec[512];
	int ok = 1, records = 0;
	size_t have = 0;
	ssize_t n;
	while ((n = read(fds[0], rec + have, size - have)) > 0) {
		have += n;
		if (have < (size_t)size)
			continue;
		for (int i = 1; i < size; i++)
			if (rec[i] != rec[0])
				ok = 0;
		records++;
		have = 0;
	}
	while (wait(NULL) > 0)
		;
	CHECK(ok && records == writers * per,
	    "writes of <= PIPE_BUF bytes are not interleaved");
	close(fds[0]);
}

static void test_fifo(void)
{
	const char *path = "/tmp/test.fifo";
	int status;

	unlink(path);
	CHECK(mkfifo(path, 0600) == 0, "mkfifo");
	struct stat st;
	CHECK(stat(path, &st) == 0 && S_ISFIFO(st.st_mode), "FIFO type");
	CHECK(open(path, O_WRONLY | O_NONBLOCK) < 0 && errno == ENXIO,
	    "non-blocking open for writing without a reader: ENXIO");

	pid_t pid = fork();
	if (pid == 0) {
		int fd = open(path, O_WRONLY);
		write(fd, "fifo!", 5);
		close(fd);
		_exit(0);
	}
	int fd = open(path, O_RDONLY);
	char buf[16] = { 0 };
	ssize_t n = 0, r;
	while ((r = read(fd, buf + n, sizeof(buf) - 1 - n)) > 0)
		n += r;
	close(fd);
	waitpid(pid, &status, 0);
	CHECK(n == 5 && strcmp(buf, "fifo!") == 0,
	    "opening blocks until both ends meet; data flows");
	unlink(path);
}

int main(void)
{
	test_basic();
	test_large_transfer();
	test_atomic();
	test_fifo();
	return DONE();
}
