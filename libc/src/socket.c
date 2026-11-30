/* SPDX-License-Identifier: BSD-2-Clause */
#include <errno.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <unistd.h>

#include "internal.h"

/* The kernel's msghdr and iovec are the same as ours. */
_Static_assert(sizeof(struct msghdr) == sizeof(struct __k_msghdr), "msghdr");
_Static_assert(sizeof(struct iovec) == sizeof(struct __k_iovec), "iovec");
_Static_assert(sizeof(struct cmsghdr) == sizeof(struct __k_cmsghdr), "cmsg");

int socket(int domain, int type, int protocol)
{
	return __SC3(socket, domain, type, protocol);
}

int socketpair(int domain, int type, int protocol, int fds[2])
{
	return __SC4(socketpair, domain, type, protocol, fds);
}

int bind(int fd, const struct sockaddr *addr, socklen_t len)
{
	return __SC3(bind, fd, addr, len);
}

int connect(int fd, const struct sockaddr *addr, socklen_t len)
{
	return __SC3(connect, fd, addr, len);
}

int listen(int fd, int backlog)
{
	return __SC2(listen, fd, backlog);
}

int accept4(int fd, struct sockaddr *restrict addr, socklen_t *restrict len,
    int flags)
{
	return __SC4(accept4, fd, addr, len, flags);
}

int accept(int fd, struct sockaddr *restrict addr, socklen_t *restrict len)
{
	return accept4(fd, addr, len, 0);
}

ssize_t sendmsg(int fd, const struct msghdr *msg, int flags)
{
	return __SC3(sendmsg, fd, msg, flags);
}

ssize_t recvmsg(int fd, struct msghdr *msg, int flags)
{
	return __SC3(recvmsg, fd, msg, flags);
}

ssize_t sendto(int fd, const void *buf, size_t n, int flags,
    const struct sockaddr *addr, socklen_t len)
{
	struct iovec iov = { (void *)buf, n };
	struct msghdr m = { (void *)addr, len, &iov, 1, NULL, 0, 0 };

	return sendmsg(fd, &m, flags);
}

ssize_t recvfrom(int fd, void *restrict buf, size_t n, int flags,
    struct sockaddr *restrict addr, socklen_t *restrict len)
{
	struct iovec iov = { buf, n };
	struct msghdr m = { addr, addr && len ? *len : 0, &iov, 1, NULL, 0, 0 };
	ssize_t r = recvmsg(fd, &m, flags);

	if (r >= 0 && addr && len)
		*len = m.msg_namelen;
	return r;
}

ssize_t send(int fd, const void *buf, size_t n, int flags)
{
	return sendto(fd, buf, n, flags, NULL, 0);
}

ssize_t recv(int fd, void *buf, size_t n, int flags)
{
	return recvfrom(fd, buf, n, flags, NULL, NULL);
}

int shutdown(int fd, int how)
{
	return __SC2(shutdown, fd, how);
}

int getsockopt(int fd, int level, int name, void *restrict val,
    socklen_t *restrict len)
{
	return __syscall_ret(__syscall5(SYS_getsockopt, fd, level, name,
	    (long)val, (long)len));
}

int setsockopt(int fd, int level, int name, const void *val, socklen_t len)
{
	return __syscall_ret(__syscall5(SYS_setsockopt, fd, level, name,
	    (long)val, (long)len));
}

int getsockname(int fd, struct sockaddr *restrict addr,
    socklen_t *restrict len)
{
	return __SC3(getsockname, fd, addr, len);
}

int getpeername(int fd, struct sockaddr *restrict addr,
    socklen_t *restrict len)
{
	return __SC3(getpeername, fd, addr, len);
}

/* There is no out-of-band data on local sockets. */
int sockatmark(int fd)
{
	int type;
	socklen_t len = sizeof(type);

	if (getsockopt(fd, SOL_SOCKET, SO_TYPE, &type, &len) < 0)
		return -1;
	return 0;
}

int getpeereid(int fd, uid_t *uid, gid_t *gid)
{
	struct ucred c;
	socklen_t len = sizeof(c);

	if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &c, &len) < 0)
		return -1;
	*uid = c.uid;
	*gid = c.gid;
	return 0;
}

ssize_t readv(int fd, const struct iovec *iov, int n)
{
	return __SC3(readv, fd, iov, n);
}

ssize_t writev(int fd, const struct iovec *iov, int n)
{
	return __SC3(writev, fd, iov, n);
}
