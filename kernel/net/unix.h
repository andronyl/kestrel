/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _NET_UNIX_H
#define _NET_UNIX_H

#include <kernel.h>

#include <abi/socket.h>

struct file;

/* Walks a user iovec array, copying in or out. */
struct iov_iter {
	const struct __k_iovec *iov;
	int		n;
	int		i;
	size_t		off;
};

/* What a receive found, for the control data. */
struct unix_recv_info {
	int		*fds;		/* room for maxfds received descriptors */
	int		maxfds;
	int		nfds;
	bool		ctrunc;		/* descriptors were dropped */
	bool		has_cred;
	struct __k_ucred cred;
	bool		truncated;
	struct __k_sockaddr_un from;
	unsigned	fromlen;
};

#define UNIX_MAX_FDS	253

int unix_create(int type, int flags, struct file **out);
int unix_socketpair(int type, int flags, struct file **a, struct file **b);
int unix_bind(struct file *f, const struct __k_sockaddr_un *a, unsigned len);
int unix_listen(struct file *f, int backlog);
int unix_connect(struct file *f, const struct __k_sockaddr_un *a,
    unsigned len);
int unix_accept(struct file *f, int flags, struct file **out,
    struct __k_sockaddr_un *peer, unsigned *peerlen);
int unix_getname(struct file *f, struct __k_sockaddr_un *a, bool peer);
int unix_shutdown(struct file *f, int how);
ssize_t unix_send(struct file *f, struct iov_iter *it, int flags,
    struct file **fds, int nfds, const struct __k_sockaddr_un *to,
    unsigned tolen);
ssize_t unix_recv(struct file *f, struct iov_iter *it, int flags,
    struct unix_recv_info *r);
int unix_setsockopt(struct file *f, int name, const void *val, unsigned len);
int unix_getsockopt(struct file *f, int name, void *val);
bool unix_is_socket(struct file *f);
int unix_type(struct file *f);

#endif
