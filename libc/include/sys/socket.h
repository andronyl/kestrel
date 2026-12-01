/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * Sockets.  Only the AF_UNIX domain exists: socket(AF_INET, ...) fails
 * with EAFNOSUPPORT, since Kestrel has no network stack.
 */
#ifndef _SYS_SOCKET_H
#define _SYS_SOCKET_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#include <sys/types.h>
#include <sys/uio.h>
#include <abi/socket.h>

typedef unsigned	socklen_t;
typedef unsigned short	sa_family_t;

#define AF_LOCAL	AF_UNIX
#define PF_UNSPEC	AF_UNSPEC
#define PF_UNIX		AF_UNIX
#define PF_LOCAL	AF_UNIX
#define PF_INET		AF_INET
#define PF_INET6	AF_INET6

struct sockaddr {
	sa_family_t	sa_family;
	char		sa_data[14];
};

struct sockaddr_storage {
	sa_family_t	ss_family;
	char		__data[126];
} __attribute__((aligned(8)));

struct msghdr {
	void		*msg_name;
	socklen_t	msg_namelen;
	struct iovec	*msg_iov;
	int		msg_iovlen;
	void		*msg_control;
	socklen_t	msg_controllen;
	int		msg_flags;
};

struct cmsghdr {
	socklen_t	cmsg_len;
	int		cmsg_level;
	int		cmsg_type;
};

/* The sender's process and user, as SO_PEERCRED and SCM_CREDENTIALS see it. */
struct ucred {
	pid_t	pid;
	uid_t	uid;
	gid_t	gid;
};

struct linger {
	int	l_onoff;
	int	l_linger;
};

#define __CMSG_ALIGN(n)	(((n) + sizeof(long) - 1) & ~(sizeof(long) - 1))
#define CMSG_ALIGN(n)	__CMSG_ALIGN(n)
#define CMSG_DATA(c)	((unsigned char *)((struct cmsghdr *)(c) + 1))
#define CMSG_SPACE(n)	(sizeof(struct cmsghdr) + __CMSG_ALIGN(n))
#define CMSG_LEN(n)	(sizeof(struct cmsghdr) + (n))
#define CMSG_FIRSTHDR(m) \
	((size_t)(m)->msg_controllen >= sizeof(struct cmsghdr) ? \
	    (struct cmsghdr *)(m)->msg_control : (struct cmsghdr *)0)
#define CMSG_NXTHDR(m, c)	__cmsg_nxthdr((m), (c))

static inline struct cmsghdr *__cmsg_nxthdr(struct msghdr *m,
    struct cmsghdr *c)
{
	char *end = (char *)m->msg_control + m->msg_controllen;
	char *next = (char *)c + __CMSG_ALIGN(c->cmsg_len);

	if (c->cmsg_len < sizeof(*c) ||
	    next + sizeof(struct cmsghdr) > end)
		return (struct cmsghdr *)0;
	if (next + __CMSG_ALIGN(((struct cmsghdr *)next)->cmsg_len) > end)
		return (struct cmsghdr *)0;
	return (struct cmsghdr *)next;
}

int socket(int domain, int type, int protocol);
int socketpair(int domain, int type, int protocol, int fds[2]);
int bind(int fd, const struct sockaddr *addr, socklen_t len);
int connect(int fd, const struct sockaddr *addr, socklen_t len);
int listen(int fd, int backlog);
int accept(int fd, struct sockaddr *restrict addr, socklen_t *restrict len);
int accept4(int fd, struct sockaddr *restrict addr, socklen_t *restrict len,
    int flags);
ssize_t send(int fd, const void *buf, size_t n, int flags);
ssize_t recv(int fd, void *buf, size_t n, int flags);
ssize_t sendto(int fd, const void *buf, size_t n, int flags,
    const struct sockaddr *addr, socklen_t len);
ssize_t recvfrom(int fd, void *restrict buf, size_t n, int flags,
    struct sockaddr *restrict addr, socklen_t *restrict len);
ssize_t sendmsg(int fd, const struct msghdr *msg, int flags);
ssize_t recvmsg(int fd, struct msghdr *msg, int flags);
int shutdown(int fd, int how);
int getsockopt(int fd, int level, int name, void *restrict val,
    socklen_t *restrict len);
int setsockopt(int fd, int level, int name, const void *val, socklen_t len);
int getsockname(int fd, struct sockaddr *restrict addr,
    socklen_t *restrict len);
int getpeername(int fd, struct sockaddr *restrict addr,
    socklen_t *restrict len);
int sockatmark(int fd);
int getpeereid(int fd, uid_t *uid, gid_t *gid);

__END_DECLS

#endif
