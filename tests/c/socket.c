/* SPDX-License-Identifier: BSD-2-Clause */
/* Unix domain sockets. */
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

#include "test.h"

static struct sockaddr_un addr(const char *path)
{
	struct sockaddr_un a;

	memset(&a, 0, sizeof(a));
	a.sun_family = AF_UNIX;
	strcpy(a.sun_path, path);
	return a;
}

static void test_pair(void)
{
	int sv[2];
	char buf[16] = "";

	CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0, "socketpair");
	CHECK(write(sv[0], "ping", 4) == 4 && read(sv[1], buf, 16) == 4 &&
	    memcmp(buf, "ping", 4) == 0, "data goes one way");
	CHECK(write(sv[1], "pong", 4) == 4 && read(sv[0], buf, 16) == 4 &&
	    memcmp(buf, "pong", 4) == 0, "and the other");

	struct stat st;
	CHECK(fstat(sv[0], &st) == 0 && S_ISSOCK(st.st_mode),
	    "fstat says it is a socket");

	struct ucred c;
	socklen_t len = sizeof(c);
	CHECK(getsockopt(sv[0], SOL_SOCKET, SO_PEERCRED, &c, &len) == 0 &&
	    c.pid == getpid() && c.uid == getuid(), "SO_PEERCRED");

	struct pollfd p = { sv[1], POLLIN, 0 };
	CHECK(poll(&p, 1, 0) == 0, "poll: nothing to read");
	send(sv[0], "x", 1, 0);
	CHECK(poll(&p, 1, 0) == 1 && (p.revents & POLLIN), "poll: readable");
	recv(sv[1], buf, 1, 0);

	fcntl(sv[1], F_SETFL, O_NONBLOCK);
	CHECK(read(sv[1], buf, 1) < 0 && errno == EAGAIN, "nonblocking: EAGAIN");

	CHECK(shutdown(sv[0], SHUT_WR) == 0 && read(sv[1], buf, 1) == 0,
	    "shutdown(SHUT_WR) gives the peer end of file");
	close(sv[0]);
	signal(SIGPIPE, SIG_IGN);
	CHECK(write(sv[1], "x", 1) < 0 && errno == EPIPE,
	    "write to a closed peer: EPIPE");
	close(sv[1]);

	/* Fill the buffer: writes must block, so use a nonblocking one. */
	socketpair(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK, 0, sv);
	static char big[65536];
	ssize_t total = 0, n;
	while ((n = write(sv[0], big, sizeof(big))) > 0)
		total += n;
	CHECK(n < 0 && errno == EAGAIN && total >= 65536,
	    "a full buffer gives EAGAIN (%ld bytes queued)", (long)total);
	p = (struct pollfd){ sv[0], POLLOUT, 0 };
	CHECK(poll(&p, 1, 0) == 0, "poll: a full socket is not writable");
	close(sv[0]);
	close(sv[1]);
}

static void test_listen(void)
{
	struct sockaddr_un a = addr("/tmp/test.sock"), got;
	socklen_t len = sizeof(got);
	int s = socket(AF_UNIX, SOCK_STREAM, 0), c, conn;
	char buf[32];

	unlink(a.sun_path);
	CHECK(bind(s, (struct sockaddr *)&a, sizeof(a)) == 0, "bind");
	struct stat st;
	CHECK(stat(a.sun_path, &st) == 0 && S_ISSOCK(st.st_mode),
	    "bind creates a socket file");
	CHECK(open(a.sun_path, O_RDWR) < 0 && errno == ENXIO,
	    "a socket file cannot be opened");
	int s2 = socket(AF_UNIX, SOCK_STREAM, 0);
	CHECK(bind(s2, (struct sockaddr *)&a, sizeof(a)) < 0 &&
	    errno == EADDRINUSE, "binding the same name: EADDRINUSE");
	close(s2);
	CHECK(listen(s, 5) == 0, "listen");
	CHECK(getsockname(s, (struct sockaddr *)&got, &len) == 0 &&
	    strcmp(got.sun_path, a.sun_path) == 0, "getsockname");

	pid_t pid = fork();
	if (pid == 0) {
		c = socket(AF_UNIX, SOCK_STREAM, 0);
		if (connect(c, (struct sockaddr *)&a, sizeof(a)) < 0)
			_exit(1);
		write(c, "hello from child", 16);
		read(c, buf, sizeof(buf));
		_exit(buf[0] == 'b' ? 0 : 2);
	}
	conn = accept(s, NULL, NULL);
	CHECK(conn >= 0, "accept");
	CHECK(read(conn, buf, sizeof(buf)) == 16 &&
	    memcmp(buf, "hello from child", 16) == 0, "server reads the client");
	write(conn, "bye", 3);
	int status;
	waitpid(pid, &status, 0);
	CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0,
	    "client reads the server's reply");
	struct ucred cr;
	len = sizeof(cr);
	CHECK(getsockopt(conn, SOL_SOCKET, SO_PEERCRED, &cr, &len) == 0 &&
	    cr.pid == pid, "SO_PEERCRED names the connecting process");
	close(conn);

	/* A refused connection, and connecting before accept. */
	c = socket(AF_UNIX, SOCK_STREAM, 0);
	struct sockaddr_un none = addr("/tmp/no-such.sock");
	CHECK(connect(c, (struct sockaddr *)&none, sizeof(none)) < 0 &&
	    errno == ENOENT, "connect to a missing name: ENOENT");
	CHECK(connect(c, (struct sockaddr *)&a, sizeof(a)) == 0,
	    "connect succeeds before accept");
	CHECK(write(c, "early", 5) == 5, "and can write at once");
	conn = accept(s, NULL, NULL);
	CHECK(read(conn, buf, 5) == 5, "the data is there after accept");
	close(conn);
	close(c);
	close(s);
	c = socket(AF_UNIX, SOCK_STREAM, 0);
	CHECK(connect(c, (struct sockaddr *)&a, sizeof(a)) < 0 &&
	    errno == ECONNREFUSED, "after close: ECONNREFUSED");
	close(c);
	unlink(a.sun_path);
}

static void test_abstract(void)
{
	struct sockaddr_un a;
	socklen_t len = offsetof(struct sockaddr_un, sun_path) + 6;
	int s = socket(AF_UNIX, SOCK_STREAM, 0);
	int c = socket(AF_UNIX, SOCK_STREAM, 0);

	memset(&a, 0, sizeof(a));
	a.sun_family = AF_UNIX;
	memcpy(a.sun_path, "\0kest", 5);
	CHECK(bind(s, (struct sockaddr *)&a, len) == 0 && listen(s, 1) == 0,
	    "bind to an abstract name");
	CHECK(connect(c, (struct sockaddr *)&a, len) == 0,
	    "connect to it");
	close(c);
	close(s);
}

static void test_rights(void)
{
	int sv[2], p[2];
	char byte = 'x', buf[8];
	char ctl[CMSG_SPACE(sizeof(int))];
	struct iovec iov = { &byte, 1 };
	struct msghdr m = { NULL, 0, &iov, 1, ctl, sizeof(ctl), 0 };

	socketpair(AF_UNIX, SOCK_STREAM, 0, sv);
	pipe(p);
	struct cmsghdr *c = CMSG_FIRSTHDR(&m);
	c->cmsg_level = SOL_SOCKET;
	c->cmsg_type = SCM_RIGHTS;
	c->cmsg_len = CMSG_LEN(sizeof(int));
	memcpy(CMSG_DATA(c), &p[1], sizeof(int));
	CHECK(sendmsg(sv[0], &m, 0) == 1, "sendmsg with SCM_RIGHTS");
	close(p[1]);

	memset(ctl, 0, sizeof(ctl));
	m.msg_controllen = sizeof(ctl);
	CHECK(recvmsg(sv[1], &m, 0) == 1, "recvmsg");
	c = CMSG_FIRSTHDR(&m);
	int fd = -1;
	if (c && c->cmsg_type == SCM_RIGHTS)
		memcpy(&fd, CMSG_DATA(c), sizeof(int));
	CHECK(fd >= 0, "a descriptor arrives");
	CHECK(write(fd, "via", 3) == 3 && read(p[0], buf, 3) == 3 &&
	    memcmp(buf, "via", 3) == 0, "it is the pipe that was sent");
	close(fd);
	close(p[0]);
	close(sv[0]);
	close(sv[1]);
}

static void test_dgram(void)
{
	struct sockaddr_un a = addr("/tmp/dgram.sock"), from;
	socklen_t len = sizeof(from);
	int s = socket(AF_UNIX, SOCK_DGRAM, 0);
	int c = socket(AF_UNIX, SOCK_DGRAM, 0);
	char buf[8];

	unlink(a.sun_path);
	bind(s, (struct sockaddr *)&a, sizeof(a));
	CHECK(sendto(c, "one", 3, 0, (struct sockaddr *)&a, sizeof(a)) == 3 &&
	    sendto(c, "two!", 4, 0, (struct sockaddr *)&a, sizeof(a)) == 4,
	    "sendto two datagrams");
	CHECK(recvfrom(s, buf, sizeof(buf), 0, (struct sockaddr *)&from,
	    &len) == 3, "datagram boundaries are kept");
	CHECK(recv(s, buf, 2, 0) == 2, "a short read truncates the datagram");
	CHECK(recv(s, buf, sizeof(buf), MSG_DONTWAIT) < 0 && errno == EAGAIN,
	    "and discards the rest");
	CHECK(socket(AF_INET, SOCK_STREAM, 0) < 0 && errno == EAFNOSUPPORT,
	    "AF_INET: EAFNOSUPPORT");
	close(s);
	close(c);
	unlink(a.sun_path);
}

int main(void)
{
	test_pair();
	test_listen();
	test_abstract();
	test_rights();
	test_dgram();
	return DONE();
}
