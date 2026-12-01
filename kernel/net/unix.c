/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * Unix domain sockets: stream, datagram and sequenced-packet sockets
 * named by a path in the file system or by a name in the abstract
 * namespace (a sun_path starting with a NUL byte).
 *
 * Every socket has a receive queue of messages.  A sender appends to the
 * queue of the socket it sends to, so a connected pair is two queues,
 * one in each direction.  A stream reader may take data from several
 * messages at once, but stops before a message that carries descriptors
 * so that they arrive with the bytes they were sent with.  Datagram and
 * sequenced-packet readers take one message at a time.
 *
 * Messages can carry open files (SCM_RIGHTS) and the sender's
 * credentials (SCM_CREDENTIALS, when the receiver asked for them).
 * A socket that is passed over itself and then closed is never freed;
 * there is no garbage collector for such cycles.
 *
 * The connecting side is connected as soon as its connection is queued
 * on the listener; accept() later hands over the server's end.
 */
#include <proc.h>
#include <vfs.h>

#include <abi/fcntl.h>
#include <abi/poll.h>
#include <abi/socket.h>
#include <abi/stat.h>

#include "unix.h"

#define SOCK_BUF	(256 * 1024)	/* bytes a receive queue may hold */

enum sock_state {
	SS_UNCONNECTED,
	SS_LISTENING,
	SS_CONNECTED,
	SS_DISCONNECTED,	/* was connected; the peer has gone */
};

struct msg {
	struct msg	*next;
	size_t		len;
	size_t		off;		/* bytes already read (streams) */
	struct file	**fds;
	int		nfds;
	struct __k_ucred cred;
	struct __k_sockaddr_un from;	/* datagrams: sender's address */
	unsigned	fromlen;
	char		data[];
};

struct unix_sock {
	unsigned	refs;
	int		type;
	enum sock_state	state;
	bool		closed;
	struct unix_sock *peer;		/* holds a reference */

	struct __k_sockaddr_un addr;
	unsigned	addrlen;	/* 0 if unbound */
	struct inode	*bound;		/* file system name, referenced */
	struct unix_sock *abstract_next;

	struct msg	*rx_head, *rx_tail;
	size_t		rx_bytes;
	bool		rx_eof;		/* the peer will send no more */
	bool		shut_rd, shut_wr;

	/* Listening */
	int		backlog;
	int		npending;
	struct unix_sock *pending_head, *pending_tail, *pending_next;

	struct __k_ucred cred;		/* ours, when created */
	struct __k_ucred peercred;
	bool		passcred;
	int		error;
	uint64_t	rcvtimeo, sndtimeo;	/* in ticks, 0 for none */
};

static struct unix_sock *abstract_list;
static const struct file_ops sock_fops;

/* Lifetime */

static struct unix_sock *sock_get(struct unix_sock *s)
{
	s->refs++;
	return s;
}

static void free_msg(struct msg *m)
{
	for (int i = 0; i < m->nfds; i++)
		file_put(m->fds[i]);
	kfree(m->fds);
	kfree(m);
}

static void sock_put(struct unix_sock *s)
{
	if (!s || --s->refs)
		return;
	while (s->rx_head) {
		struct msg *m = s->rx_head;
		s->rx_head = m->next;
		free_msg(m);
	}
	kfree(s);
}

static void current_cred(struct __k_ucred *c)
{
	c->pid = current->tgid;
	c->uid = current->cred.euid;
	c->gid = current->cred.egid;
}

static struct unix_sock *sock_alloc(int type)
{
	struct unix_sock *s = kzalloc(sizeof(*s));

	if (!s)
		return NULL;
	s->refs = 1;
	s->type = type;
	s->state = SS_UNCONNECTED;
	current_cred(&s->cred);
	s->peercred = (struct __k_ucred){ 0, (uid_t)-1, (gid_t)-1 };
	return s;
}

/* Wrap a socket in an open file; the file takes over the reference. */
static struct file *sock_file(struct unix_sock *s, int nonblock)
{
	struct inode *ino = inode_alloc(DEV_SOCKFS, S_IFSOCK | 0777);
	struct file *f;

	if (!ino)
		return NULL;
	ino->nlink = 0;
	ino->fops = &sock_fops;
	f = file_alloc(ino, O_RDWR | (nonblock ? O_NONBLOCK : 0));
	iput(ino);
	if (f)
		f->priv = s;
	return f;
}

static struct unix_sock *file_sock(struct file *f)
{
	return f && f->fops == &sock_fops ? f->priv : NULL;
}

static bool is_stream(const struct unix_sock *s)
{
	return s->type == SOCK_STREAM;
}

static bool is_connection(const struct unix_sock *s)
{
	return s->type != SOCK_DGRAM;
}

/* Break a connection from s's side: the peer sees end of file. */
static void disconnect(struct unix_sock *s)
{
	struct unix_sock *p = s->peer;

	if (!p)
		return;
	s->peer = NULL;
	if (is_connection(s) && p->peer == s) {
		p->peer = NULL;
		p->rx_eof = true;
		p->state = SS_DISCONNECTED;
		sock_put(s);		/* p's reference to us */
		wakeup(p);
	}
	sock_put(p);			/* our reference to p */
}

static void sock_release(struct file *f)
{
	struct unix_sock *s = f->priv;

	s->closed = true;
	if (s->bound) {
		s->bound->sock = NULL;
		iput(s->bound);
		s->bound = NULL;
	}
	for (struct unix_sock **pp = &abstract_list; *pp;
	    pp = &(*pp)->abstract_next) {
		if (*pp == s) {
			*pp = s->abstract_next;
			break;
		}
	}
	/* Connections nobody accepted are refused after the fact. */
	while (s->pending_head) {
		struct unix_sock *n = s->pending_head;
		s->pending_head = n->pending_next;
		disconnect(n);
		sock_put(n);
	}
	disconnect(s);
	wakeup(s);
	sock_put(s);
}

/* Addresses */

/*
 * Check a user's sockaddr_un.  Fills *abstract and the name length:
 * the bytes after the NUL for an abstract name, the path for a file.
 */
static int parse_addr(const struct __k_sockaddr_un *a, unsigned len,
    bool *abstract, size_t *namelen)
{
	if (len <= 2 || len > sizeof(*a) || a->sun_family != AF_UNIX)
		return len >= 2 && a->sun_family != AF_UNIX ? -EAFNOSUPPORT :
		    -EINVAL;
	len -= 2;
	if (a->sun_path[0] == '\0') {
		*abstract = true;
		*namelen = len - 1;
		return 0;
	}
	*abstract = false;
	*namelen = strnlen(a->sun_path, len);
	return 0;
}

static struct unix_sock *find_abstract(const struct __k_sockaddr_un *a,
    unsigned len)
{
	for (struct unix_sock *s = abstract_list; s; s = s->abstract_next)
		if (s->addrlen == len && memcmp(&s->addr, a, len) == 0)
			return s;
	return NULL;
}

/* A path name as a kernel string, or an ERR_PTR. */
static char *addr_path(const struct __k_sockaddr_un *a, size_t namelen)
{
	char *path = kmalloc(namelen + 1);

	if (!path)
		return ERR_PTR(-ENOMEM);
	memcpy(path, a->sun_path, namelen);
	path[namelen] = '\0';
	return path;
}

int unix_bind(struct file *f, const struct __k_sockaddr_un *a, unsigned len)
{
	struct unix_sock *s = file_sock(f);
	struct inode *ino;
	bool abstract;
	size_t namelen;
	int err;

	if ((err = parse_addr(a, len, &abstract, &namelen)) != 0)
		return err;
	if (s->addrlen)
		return -EINVAL;
	if (abstract) {
		if (find_abstract(a, len))
			return -EADDRINUSE;
		s->abstract_next = abstract_list;
		abstract_list = s;
	} else {
		char *path = addr_path(a, namelen);
		if (IS_ERR(path))
			return PTR_ERR(path);
		err = vfs_mknod(path, S_IFSOCK | (0777 & ~current->umask), 0);
		if (!err)
			err = vfs_lookup(path, 0, &ino);
		kfree(path);
		if (err)
			return err == -EEXIST ? -EADDRINUSE : err;
		ino->sock = s;
		s->bound = ino;
		len = 2 + namelen + 1;
	}
	memcpy(&s->addr, a, MIN(len, sizeof(s->addr)));
	s->addrlen = len;
	return 0;
}

/* Find the socket an address names; returns a new reference. */
static int lookup_addr(const struct __k_sockaddr_un *a, unsigned len,
    struct unix_sock **out)
{
	struct unix_sock *t;
	bool abstract;
	size_t namelen;
	int err;

	if ((err = parse_addr(a, len, &abstract, &namelen)) != 0)
		return err;
	if (abstract) {
		t = find_abstract(a, len);
	} else {
		struct inode *ino;
		char *path = addr_path(a, namelen);
		if (IS_ERR(path))
			return PTR_ERR(path);
		err = vfs_lookup(path, LOOKUP_FOLLOW, &ino);
		kfree(path);
		if (err)
			return err;
		if (!S_ISSOCK(ino->mode)) {
			iput(ino);
			return -ECONNREFUSED;
		}
		err = inode_permission(ino, W_OK);
		t = ino->sock;
		iput(ino);
		if (err)
			return err;
	}
	if (!t || t->closed)
		return -ECONNREFUSED;
	*out = sock_get(t);
	return 0;
}

static unsigned copy_addr(const struct unix_sock *s, void *out)
{
	struct __k_sockaddr_un *a = out;

	if (!s || !s->addrlen) {
		memset(a, 0, sizeof(*a));
		a->sun_family = AF_UNIX;
		return 2;
	}
	memcpy(a, &s->addr, s->addrlen);
	return s->addrlen;
}

int unix_getname(struct file *f, struct __k_sockaddr_un *a, bool peer)
{
	struct unix_sock *s = file_sock(f);

	if (peer) {
		if (!s->peer || s->state != SS_CONNECTED)
			return -ENOTCONN;
		return copy_addr(s->peer, a);
	}
	return copy_addr(s, a);
}

/* Waiting */

/*
 * Sleep on chan.  -EAGAIN if the caller may not block, or when the
 * socket's timeout (SO_RCVTIMEO, SO_SNDTIMEO) runs out.
 */
static int wait_on(const void *chan, bool nonblock, uint64_t timeout,
    uint64_t *deadline)
{
	int err;

	if (nonblock)
		return -EAGAIN;
	if (timeout && !*deadline)
		*deadline = ticks + timeout;
	err = sleep_on_deadline(chan, true, *deadline);
	if (!err && *deadline && ticks >= *deadline)
		return -EAGAIN;
	return err;
}

/* Connecting */

int unix_listen(struct file *f, int backlog)
{
	struct unix_sock *s = file_sock(f);

	if (!is_connection(s))
		return -EOPNOTSUPP;
	if (!s->addrlen || s->state == SS_CONNECTED)
		return -EINVAL;
	s->backlog = MIN(MAX(backlog, 1), SOMAXCONN);
	s->state = SS_LISTENING;
	return 0;
}

int unix_connect(struct file *f, const struct __k_sockaddr_un *a,
    unsigned len)
{
	struct unix_sock *s = file_sock(f), *t, *n;
	uint64_t deadline = 0;
	int err;

	if (s->type == SOCK_DGRAM) {
		/* AF_UNSPEC dissolves the association. */
		if (len >= 2 && a->sun_family == AF_UNSPEC) {
			disconnect(s);
			s->state = SS_UNCONNECTED;
			return 0;
		}
		if ((err = lookup_addr(a, len, &t)) != 0)
			return err;
		if (t->type != SOCK_DGRAM) {
			sock_put(t);
			return -EPROTOTYPE;
		}
		disconnect(s);
		s->peer = t;
		s->state = SS_CONNECTED;
		return 0;
	}

	if (s->state == SS_CONNECTED)
		return -EISCONN;
	if (s->state == SS_LISTENING)
		return -EINVAL;
	if ((err = lookup_addr(a, len, &t)) != 0)
		return err;
	if (t->type != s->type) {
		sock_put(t);
		return -EPROTOTYPE;
	}
	while (t->state == SS_LISTENING && t->npending >= t->backlog &&
	    !t->closed) {
		err = wait_on(t, f->flags & O_NONBLOCK, s->sndtimeo, &deadline);
		if (err) {
			sock_put(t);
			return err;
		}
	}
	if (t->state != SS_LISTENING || t->closed) {
		sock_put(t);
		return -ECONNREFUSED;
	}

	/* The server's end, waiting to be accepted. */
	if (!(n = sock_alloc(s->type))) {
		sock_put(t);
		return -ENOMEM;
	}
	n->cred = t->cred;
	n->addr = t->addr;
	n->addrlen = t->addrlen;
	n->state = s->state = SS_CONNECTED;
	n->peer = sock_get(s);
	s->peer = sock_get(n);
	current_cred(&n->peercred);
	s->peercred = t->cred;

	/* The listener's queue holds the reference sock_alloc gave us. */
	if (t->pending_tail)
		t->pending_tail->pending_next = n;
	else
		t->pending_head = n;
	t->pending_tail = n;
	t->npending++;
	wakeup(t);
	sock_put(t);
	return 0;
}

int unix_accept(struct file *f, int flags, struct file **out,
    struct __k_sockaddr_un *peer, unsigned *peerlen)
{
	struct unix_sock *s = file_sock(f), *n;
	uint64_t deadline = 0;
	int err;

	if (s->state != SS_LISTENING)
		return -EINVAL;
	while (!s->pending_head) {
		err = wait_on(s, f->flags & O_NONBLOCK, s->rcvtimeo, &deadline);
		if (err)
			return err;
	}
	n = s->pending_head;
	if (!(*out = sock_file(n, flags & SOCK_NONBLOCK)))
		return -ENOMEM;
	s->pending_head = n->pending_next;
	if (!s->pending_head)
		s->pending_tail = NULL;
	n->pending_next = NULL;
	s->npending--;
	wakeup(s);			/* room for another connect() */
	if (peer)
		*peerlen = copy_addr(n->peer, peer);
	return 0;
}

int unix_socketpair(int type, int flags, struct file **a, struct file **b)
{
	struct unix_sock *x = sock_alloc(type), *y = sock_alloc(type);

	if (!x || !y) {
		kfree(x);
		kfree(y);
		return -ENOMEM;
	}
	x->peer = sock_get(y);
	y->peer = sock_get(x);
	x->state = y->state = SS_CONNECTED;
	x->peercred = y->cred;
	y->peercred = x->cred;
	*a = sock_file(x, flags & SOCK_NONBLOCK);
	*b = sock_file(y, flags & SOCK_NONBLOCK);
	if (!*a || !*b) {
		if (*a)
			file_put(*a);
		else
			sock_put(x);
		if (*b)
			file_put(*b);
		else
			sock_put(y);
		return -ENOMEM;
	}
	return 0;
}

int unix_create(int type, int flags, struct file **out)
{
	struct unix_sock *s;

	if (type != SOCK_STREAM && type != SOCK_DGRAM &&
	    type != SOCK_SEQPACKET)
		return -EPROTONOSUPPORT;
	if (!(s = sock_alloc(type)))
		return -ENOMEM;
	if (!(*out = sock_file(s, flags & SOCK_NONBLOCK))) {
		sock_put(s);
		return -ENOMEM;
	}
	return 0;
}

int unix_shutdown(struct file *f, int how)
{
	struct unix_sock *s = file_sock(f);

	if (how < SHUT_RD || how > SHUT_RDWR)
		return -EINVAL;
	if (is_connection(s) && s->state != SS_CONNECTED)
		return -ENOTCONN;
	if (how != SHUT_WR)
		s->shut_rd = true;
	if (how != SHUT_RD) {
		s->shut_wr = true;
		if (s->peer && is_connection(s)) {
			s->peer->rx_eof = true;
			wakeup(s->peer);
		}
	}
	wakeup(s);
	return 0;
}

/* Data */

static size_t iter_left(const struct iov_iter *it)
{
	size_t left = 0;

	for (int i = it->i; i < it->n; i++)
		left += it->iov[i].iov_len - (i == it->i ? it->off : 0);
	return left;
}

static int iter_copy(struct iov_iter *it, void *kbuf, size_t len, bool out)
{
	char *k = kbuf;

	while (len && it->i < it->n) {
		const struct __k_iovec *v = &it->iov[it->i];
		size_t n = MIN(len, v->iov_len - it->off);
		void *u = (char *)v->iov_base + it->off;
		int err = out ? copy_to_user(u, k, n) : copy_from_user(k, u, n);
		if (err)
			return err;
		k += n;
		len -= n;
		it->off += n;
		if (it->off == v->iov_len) {
			it->i++;
			it->off = 0;
		}
	}
	return 0;
}

static size_t rx_space(const struct unix_sock *t)
{
	return t->rx_bytes < SOCK_BUF ? SOCK_BUF - t->rx_bytes : 0;
}

static void enqueue(struct unix_sock *t, struct msg *m)
{
	if (t->rx_tail)
		t->rx_tail->next = m;
	else
		t->rx_head = m;
	t->rx_tail = m;
	t->rx_bytes += m->len;
	wakeup(t);
}

static struct msg *new_msg(struct unix_sock *s, size_t len)
{
	struct msg *m = kmalloc(sizeof(*m) + len);

	if (!m)
		return NULL;
	memset(m, 0, sizeof(*m));
	m->len = len;
	current_cred(&m->cred);
	m->fromlen = copy_addr(s, &m->from);
	return m;
}

static int broken_pipe(int flags)
{
	if (!(flags & MSG_NOSIGNAL))
		signal_send(current, SIGPIPE);
	return -EPIPE;
}

/*
 * Send.  fds (with nfds entries) are attached to the first message and
 * consumed on success.  to/tolen give a datagram destination.
 */
ssize_t unix_send(struct file *f, struct iov_iter *it, int flags,
    struct file **fds, int nfds, const struct __k_sockaddr_un *to,
    unsigned tolen)
{
	struct unix_sock *s = file_sock(f), *t;
	bool nonblock = (f->flags & O_NONBLOCK) || (flags & MSG_DONTWAIT);
	size_t total = iter_left(it), done = 0;
	uint64_t deadline = 0;
	int err = 0;

	if (s->shut_wr)
		return broken_pipe(flags);

	if (!is_stream(s)) {
		/* One message, all or nothing. */
		if (s->type == SOCK_DGRAM && to) {
			if ((err = lookup_addr(to, tolen, &t)) != 0)
				return err;
			if (t->type != SOCK_DGRAM) {
				sock_put(t);
				return -EPROTOTYPE;
			}
		} else if (s->state != SS_CONNECTED || !s->peer) {
			if (s->state == SS_DISCONNECTED)
				return broken_pipe(flags);
			return s->type == SOCK_DGRAM ? -EDESTADDRREQ : -ENOTCONN;
		} else {
			t = sock_get(s->peer);
		}
		if (total > SOCK_BUF) {
			sock_put(t);
			return -EMSGSIZE;
		}
		while (!t->closed && !t->shut_rd && rx_space(t) < total) {
			if ((err = wait_on(t, nonblock, s->sndtimeo, &deadline))) {
				sock_put(t);
				return err;
			}
		}
		if (t->closed || t->shut_rd) {
			sock_put(t);
			return s->type == SOCK_DGRAM ? -ECONNREFUSED :
			    broken_pipe(flags);
		}
		struct msg *m = new_msg(s, total);
		if (!m) {
			sock_put(t);
			return -ENOMEM;
		}
		if ((err = iter_copy(it, m->data, total, false)) != 0) {
			kfree(m);
			sock_put(t);
			return err;
		}
		m->fds = fds;
		m->nfds = nfds;
		enqueue(t, m);
		sock_put(t);
		return total;
	}

	/* Streams: as many messages as the receiver's space allows. */
	if (s->state != SS_CONNECTED)
		return s->state == SS_DISCONNECTED ? broken_pipe(flags) :
		    -ENOTCONN;
	while (done < total || (total == 0 && nfds && done == 0)) {
		t = s->peer;
		if (!t || t->shut_rd)
			return done ? (ssize_t)done : broken_pipe(flags);
		size_t space = rx_space(t);
		if (space == 0) {
			if ((err = wait_on(t, nonblock, s->sndtimeo, &deadline)))
				break;
			continue;
		}
		size_t n = MIN(MIN(total - done, space), 64 * 1024);
		struct msg *m = new_msg(s, n);
		if (!m) {
			err = -ENOMEM;
			break;
		}
		if ((err = iter_copy(it, m->data, n, false)) != 0) {
			kfree(m);
			break;
		}
		if (nfds) {
			m->fds = fds;
			m->nfds = nfds;
			nfds = 0;
		}
		enqueue(t, m);
		done += n;
		if (total == 0)
			break;
	}
	if (done || (total == 0 && !err))
		return done;
	return err;
}

/* Install received descriptors; returns how many fit. */
static int install_fds(struct msg *m, int *fdout, int max, bool cloexec)
{
	int i;

	for (i = 0; i < m->nfds && i < max; i++) {
		int fd = fd_alloc(current, m->fds[i], 0,
		    cloexec ? FD_CLOEXEC : 0);
		if (fd < 0)
			break;
		fdout[i] = fd;
		m->fds[i] = NULL;
	}
	for (int j = i; j < m->nfds; j++)
		file_put(m->fds[j]);
	m->nfds = 0;
	return i;
}

/*
 * Receive.  Fills *r with what the control data should report; the
 * caller writes it out.  Returns the byte count (for MSG_TRUNC on a
 * datagram socket, the full message length).
 */
ssize_t unix_recv(struct file *f, struct iov_iter *it, int flags,
    struct unix_recv_info *r)
{
	struct unix_sock *s = file_sock(f);
	bool nonblock = (f->flags & O_NONBLOCK) || (flags & MSG_DONTWAIT);
	bool peek = flags & MSG_PEEK;
	size_t want = iter_left(it), done = 0;
	uint64_t deadline = 0;
	int err;

	r->nfds = 0;
	r->ctrunc = false;
	r->has_cred = false;
	r->truncated = false;
	r->fromlen = 0;

	if (s->state == SS_LISTENING)
		return -EINVAL;
	if (is_connection(s) && s->state == SS_UNCONNECTED)
		return -ENOTCONN;

	for (;;) {
		while (!s->rx_head) {
			if (s->rx_eof || s->shut_rd || done)
				return done;
			if (s->state == SS_DISCONNECTED)
				return done;
			err = wait_on(s, nonblock, s->rcvtimeo, &deadline);
			if (err)
				return err;
		}

		struct msg *m = s->rx_head;
		if (done && (m->nfds || r->nfds))
			return done;	/* descriptors start a new read */
		if (!done) {
			r->cred = m->cred;
			r->has_cred = s->passcred;
			memcpy(&r->from, &m->from, sizeof(r->from));
			r->fromlen = m->fromlen;
		}
		size_t avail = m->len - m->off;
		size_t n = MIN(avail, want - done);
		if ((err = iter_copy(it, m->data + m->off, n, true)) != 0)
			return done ? (ssize_t)done : err;
		done += n;
		if (peek)
			return is_stream(s) ? (ssize_t)done :
			    (flags & MSG_TRUNC) ? (ssize_t)m->len : (ssize_t)done;
		if (m->nfds) {
			int sent = m->nfds;
			r->nfds = install_fds(m, r->fds, r->maxfds,
			    flags & MSG_CMSG_CLOEXEC);
			r->ctrunc = r->nfds < sent;
		}

		if (!is_stream(s)) {
			r->truncated = n < avail;
			s->rx_head = m->next;
			if (!s->rx_head)
				s->rx_tail = NULL;
			s->rx_bytes -= m->len;
			ssize_t ret = (flags & MSG_TRUNC) ? (ssize_t)m->len :
			    (ssize_t)done;
			free_msg(m);
			wakeup(s);
			return ret;
		}

		m->off += n;
		s->rx_bytes -= n;
		if (m->off == m->len) {
			s->rx_head = m->next;
			if (!s->rx_head)
				s->rx_tail = NULL;
			free_msg(m);
		}
		wakeup(s);
		if (done == want)
			return done;
		/* Without MSG_WAITALL, return what has arrived so far. */
		if (!(flags & MSG_WAITALL) && !s->rx_head)
			return done;
	}
}

/* Options */

int unix_setsockopt(struct file *f, int name, const void *val, unsigned len)
{
	struct unix_sock *s = file_sock(f);
	int v = 0;

	if (name == SO_RCVTIMEO || name == SO_SNDTIMEO) {
		const struct { __k_int64 sec; __k_int32 usec; } *tv = val;
		if (len < 12 || tv->sec < 0 || tv->usec < 0 ||
		    tv->usec >= 1000000)
			return -EINVAL;
		uint64_t t = (uint64_t)tv->sec * HZ +
		    ((uint64_t)tv->usec * HZ + 999999) / 1000000;
		if (name == SO_RCVTIMEO)
			s->rcvtimeo = t;
		else
			s->sndtimeo = t;
		return 0;
	}
	if (len >= sizeof(int))
		memcpy(&v, val, sizeof(v));
	switch (name) {
	case SO_PASSCRED:
		s->passcred = v != 0;
		return 0;
	case SO_REUSEADDR:
	case SO_KEEPALIVE:
	case SO_SNDBUF:
	case SO_RCVBUF:
	case SO_LINGER:
	case SO_DEBUG:
	case SO_RCVLOWAT:
	case SO_SNDLOWAT:
	case SO_BROADCAST:
	case SO_OOBINLINE:
	case SO_DONTROUTE:
		return 0;		/* accepted; no effect on local sockets */
	default:
		return -ENOPROTOOPT;
	}
}

/* Returns the option's length, written into val (at most 16 bytes). */
int unix_getsockopt(struct file *f, int name, void *val)
{
	struct unix_sock *s = file_sock(f);
	int *v = val;

	switch (name) {
	case SO_TYPE:
		*v = s->type;
		return sizeof(int);
	case SO_DOMAIN:
		*v = AF_UNIX;
		return sizeof(int);
	case SO_PROTOCOL:
		*v = 0;
		return sizeof(int);
	case SO_ERROR:
		*v = s->error;
		s->error = 0;
		return sizeof(int);
	case SO_ACCEPTCONN:
		*v = s->state == SS_LISTENING;
		return sizeof(int);
	case SO_PASSCRED:
		*v = s->passcred;
		return sizeof(int);
	case SO_SNDBUF:
	case SO_RCVBUF:
		*v = SOCK_BUF;
		return sizeof(int);
	case SO_REUSEADDR:
	case SO_KEEPALIVE:
	case SO_DEBUG:
	case SO_BROADCAST:
	case SO_OOBINLINE:
	case SO_DONTROUTE:
		*v = 0;
		return sizeof(int);
	case SO_RCVLOWAT:
	case SO_SNDLOWAT:
		*v = 1;
		return sizeof(int);
	case SO_LINGER:
		memset(val, 0, sizeof(struct __k_linger));
		return sizeof(struct __k_linger);
	case SO_PEERCRED:
		memcpy(val, &s->peercred, sizeof(s->peercred));
		return sizeof(s->peercred);
	case SO_RCVTIMEO:
	case SO_SNDTIMEO: {
		uint64_t t = name == SO_RCVTIMEO ? s->rcvtimeo : s->sndtimeo;
		struct { __k_int64 sec; __k_int32 usec, pad; } tv = {
			t / HZ, (t % HZ) * (1000000 / HZ), 0 };
		memcpy(val, &tv, sizeof(tv));
		return sizeof(tv);
	}
	default:
		return -ENOPROTOOPT;
	}
}

/* File operations: read(), write() and friends on a socket. */

static ssize_t sock_read(struct file *f, void *buf, size_t n, off_t *off)
{
	struct __k_iovec v = { buf, n };
	struct iov_iter it = { &v, 1, 0, 0 };
	struct unix_recv_info r = { .maxfds = 0 };
	(void)off;

	return unix_recv(f, &it, 0, &r);
}

static ssize_t sock_write(struct file *f, const void *buf, size_t n,
    off_t *off)
{
	struct __k_iovec v = { (void *)buf, n };
	struct iov_iter it = { &v, 1, 0, 0 };
	(void)off;

	return unix_send(f, &it, 0, NULL, 0, NULL, 0);
}

static int sock_poll(struct file *f)
{
	struct unix_sock *s = f->priv;
	int ev = 0;

	if (s->state == SS_LISTENING)
		return s->pending_head ? POLLIN : 0;
	if (s->rx_head || s->rx_eof || s->shut_rd)
		ev |= POLLIN;
	if (s->state == SS_DISCONNECTED || (s->rx_eof && s->shut_wr))
		ev |= POLLHUP;
	if (s->error)
		ev |= POLLERR;
	if (s->shut_wr)
		return ev;
	if (s->type == SOCK_DGRAM && !s->peer)
		ev |= POLLOUT;
	else if (s->peer && !s->peer->closed && rx_space(s->peer) > 0)
		ev |= POLLOUT;
	return ev;
}

static int sock_ioctl(struct file *f, unsigned long req, void *arg)
{
	struct unix_sock *s = f->priv;
	int n;

	switch (req) {
	case FIONREAD:
		if (is_stream(s))
			n = s->rx_bytes;
		else
			n = s->rx_head ? (int)s->rx_head->len : 0;
		return copy_to_user(arg, &n, sizeof(n));
	case SIOCGIFCONF: {
		/* struct ifconf: no network interfaces, so a length of 0. */
		int len = 0;
		return copy_to_user(arg, &len, sizeof(len));
	}
	case FIONBIO:
		if (copy_from_user(&n, arg, sizeof(n)))
			return -EFAULT;
		if (n)
			f->flags |= O_NONBLOCK;
		else
			f->flags &= ~O_NONBLOCK;
		return 0;
	default:
		return -ENOTTY;
	}
}

static const struct file_ops sock_fops = {
	.release = sock_release,
	.read = sock_read,
	.write = sock_write,
	.poll = sock_poll,
	.ioctl = sock_ioctl,
};

bool unix_is_socket(struct file *f)
{
	return file_sock(f) != NULL;
}

int unix_type(struct file *f)
{
	return file_sock(f)->type;
}
