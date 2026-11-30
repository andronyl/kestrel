/* SPDX-License-Identifier: BSD-2-Clause */
/* Socket system calls, and readv/writev. */
#include <proc.h>
#include <sys.h>
#include <vfs.h>

#include <abi/fcntl.h>
#include <abi/socket.h>

#include "../net/unix.h"

#define CMSG_HDR	sizeof(struct __k_cmsghdr)
#define CMSG_ALIGN(n)	ALIGN_UP((n), 4)

static int sock_fd(int fd, struct file **out)
{
	struct file *f = fd_get(fd);

	if (!f)
		return -EBADF;
	if (!unix_is_socket(f))
		return -ENOTSOCK;
	*out = f;
	return 0;
}

static int install(struct file *f, int flags)
{
	int fd = fd_alloc(current, f, 0,
	    (flags & SOCK_CLOEXEC) ? FD_CLOEXEC : 0);

	if (fd < 0)
		file_put(f);
	return fd;
}

static int check_family(int domain, int type, int proto)
{
	if (domain == AF_INET || domain == AF_INET6)
		return -EAFNOSUPPORT;	/* no network stack */
	if (domain != AF_UNIX)
		return -EAFNOSUPPORT;
	if (type & ~(SOCK_TYPE_MASK | SOCK_NONBLOCK | SOCK_CLOEXEC))
		return -EINVAL;
	if (proto != 0)
		return -EPROTONOSUPPORT;
	return 0;
}

long sys_socket(int domain, int type, int proto)
{
	struct file *f;
	int err = check_family(domain, type, proto);

	if (err)
		return err;
	if ((err = unix_create(type & SOCK_TYPE_MASK, type, &f)) != 0)
		return err;
	return install(f, type);
}

long sys_socketpair(int domain, int type, int proto, int *usv)
{
	struct file *a, *b;
	int err = check_family(domain, type, proto), sv[2];

	if (err)
		return err;
	if (uaccess_ok(usv, sizeof(sv), true))
		return -EFAULT;
	if ((type & SOCK_TYPE_MASK) != SOCK_STREAM &&
	    (type & SOCK_TYPE_MASK) != SOCK_DGRAM &&
	    (type & SOCK_TYPE_MASK) != SOCK_SEQPACKET)
		return -EPROTONOSUPPORT;
	if ((err = unix_socketpair(type & SOCK_TYPE_MASK, type, &a, &b)) != 0)
		return err;
	if ((sv[0] = install(a, type)) < 0) {
		file_put(b);
		return sv[0];
	}
	if ((sv[1] = install(b, type)) < 0) {
		fd_close(current, sv[0]);
		return sv[1];
	}
	return copy_to_user(usv, sv, sizeof(sv));
}

static int get_addr(const void *uaddr, unsigned len,
    struct __k_sockaddr_un *a)
{
	if (len > sizeof(*a))
		return -EINVAL;
	memset(a, 0, sizeof(*a));
	return copy_from_user(a, uaddr, len);
}

/* Copy an address out, truncated to the caller's buffer as POSIX says. */
static int put_addr(void *uaddr, unsigned *ulen,
    const struct __k_sockaddr_un *a, unsigned len)
{
	unsigned room;

	if (!uaddr)
		return 0;
	if (copy_from_user(&room, ulen, sizeof(room)))
		return -EFAULT;
	if (copy_to_user(uaddr, a, MIN(room, len)))
		return -EFAULT;
	return copy_to_user(ulen, &len, sizeof(len));
}

long sys_bind(int fd, const void *uaddr, unsigned len)
{
	struct __k_sockaddr_un a;
	struct file *f;
	int err;

	if ((err = sock_fd(fd, &f)) || (err = get_addr(uaddr, len, &a)))
		return err;
	return unix_bind(f, &a, len);
}

long sys_connect(int fd, const void *uaddr, unsigned len)
{
	struct __k_sockaddr_un a;
	struct file *f;
	int err;

	if ((err = sock_fd(fd, &f)) || (err = get_addr(uaddr, len, &a)))
		return err;
	return unix_connect(f, &a, len);
}

long sys_listen(int fd, int backlog)
{
	struct file *f;
	int err = sock_fd(fd, &f);

	return err ? err : unix_listen(f, backlog);
}

long sys_accept4(int fd, void *uaddr, unsigned *ulen, int flags)
{
	struct __k_sockaddr_un a;
	struct file *f, *nf;
	unsigned len;
	int err, nfd;

	if ((err = sock_fd(fd, &f)) != 0)
		return err;
	if (flags & ~(SOCK_NONBLOCK | SOCK_CLOEXEC))
		return -EINVAL;
	if (uaddr && uaccess_ok(ulen, sizeof(*ulen), true))
		return -EFAULT;
	if ((err = unix_accept(f, flags, &nf, &a, &len)) != 0)
		return err;
	if ((nfd = install(nf, flags)) < 0)
		return nfd;
	if ((err = put_addr(uaddr, ulen, &a, len)) != 0)
		return err;
	return nfd;
}

static long getname(int fd, void *uaddr, unsigned *ulen, bool peer)
{
	struct __k_sockaddr_un a;
	struct file *f;
	int err, len;

	if ((err = sock_fd(fd, &f)) != 0)
		return err;
	if ((len = unix_getname(f, &a, peer)) < 0)
		return len;
	if (!uaddr)
		return -EFAULT;
	return put_addr(uaddr, ulen, &a, len);
}

long sys_getsockname(int fd, void *uaddr, unsigned *ulen)
{
	return getname(fd, uaddr, ulen, false);
}

long sys_getpeername(int fd, void *uaddr, unsigned *ulen)
{
	return getname(fd, uaddr, ulen, true);
}

long sys_shutdown(int fd, int how)
{
	struct file *f;
	int err = sock_fd(fd, &f);

	return err ? err : unix_shutdown(f, how);
}

long sys_setsockopt(int fd, int level, int name, const void *uval,
    unsigned len)
{
	char val[16];
	struct file *f;
	int err;

	if ((err = sock_fd(fd, &f)) != 0)
		return err;
	if (level != SOL_SOCKET)
		return -ENOPROTOOPT;
	memset(val, 0, sizeof(val));
	if (copy_from_user(val, uval, MIN(len, sizeof(val))))
		return -EFAULT;
	return unix_setsockopt(f, name, val, len);
}

long sys_getsockopt(int fd, int level, int name, void *uval, unsigned *ulen)
{
	char val[16];
	struct file *f;
	unsigned room;
	int err, len;

	if ((err = sock_fd(fd, &f)) != 0)
		return err;
	if (level != SOL_SOCKET)
		return -ENOPROTOOPT;
	if (copy_from_user(&room, ulen, sizeof(room)))
		return -EFAULT;
	if ((len = unix_getsockopt(f, name, val)) < 0)
		return len;
	len = MIN((unsigned)len, room);
	if (copy_to_user(uval, val, len))
		return -EFAULT;
	return copy_to_user(ulen, &len, sizeof(len));
}

/* Copy in and check an iovec array; the caller frees *out. */
static int get_iov(const struct __k_iovec *uiov, int n,
    struct __k_iovec **out)
{
	struct __k_iovec *iov;
	size_t total = 0;

	if (n < 0 || n > __K_IOV_MAX)
		return -EINVAL;
	if (!(iov = kmalloc(MAX(n, 1) * sizeof(*iov))))
		return -ENOMEM;
	if (copy_from_user(iov, uiov, n * sizeof(*iov))) {
		kfree(iov);
		return -EFAULT;
	}
	for (int i = 0; i < n; i++) {
		total += iov[i].iov_len;
		if (total > SSIZE_MAX || iov[i].iov_len > SSIZE_MAX) {
			kfree(iov);
			return -EINVAL;
		}
	}
	*out = iov;
	return 0;
}

/* Collect the descriptors of the SCM_RIGHTS messages in a control buffer. */
static int get_rights(const void *uctl, unsigned ctllen, struct file ***out,
    int *nout)
{
	char *ctl;
	struct file **fds = NULL;
	int nfds = 0, err = 0;
	unsigned off = 0;

	*out = NULL;
	*nout = 0;
	if (!ctllen)
		return 0;
	if (ctllen > 4096)
		return -EINVAL;
	if (!(ctl = kmalloc(ctllen)))
		return -ENOMEM;
	if (copy_from_user(ctl, uctl, ctllen)) {
		kfree(ctl);
		return -EFAULT;
	}
	while (off + CMSG_HDR <= ctllen) {
		struct __k_cmsghdr *c = (void *)(ctl + off);
		if (c->cmsg_len < CMSG_HDR || off + c->cmsg_len > ctllen) {
			err = -EINVAL;
			break;
		}
		if (c->cmsg_level != SOL_SOCKET) {
			err = -EINVAL;
			break;
		}
		if (c->cmsg_type == SCM_RIGHTS) {
			int n = (c->cmsg_len - CMSG_HDR) / sizeof(int);
			int *v = (int *)(c + 1);
			if (nfds + n > UNIX_MAX_FDS) {
				err = -EINVAL;
				break;
			}
			struct file **nf = krealloc(fds,
			    (nfds + n) * sizeof(*fds));
			if (!nf) {
				err = -ENOMEM;
				break;
			}
			fds = nf;
			for (int i = 0; i < n; i++) {
				struct file *f = fd_get(v[i]);
				if (!f) {
					err = -EBADF;
					break;
				}
				fds[nfds++] = file_get(f);
			}
			if (err)
				break;
		} else if (c->cmsg_type != SCM_CREDENTIALS) {
			/* Credentials are always the sender's real ones. */
			err = -EINVAL;
			break;
		}
		off += CMSG_ALIGN(c->cmsg_len);
	}
	kfree(ctl);
	if (err) {
		for (int i = 0; i < nfds; i++)
			file_put(fds[i]);
		kfree(fds);
		return err;
	}
	*out = fds;
	*nout = nfds;
	return 0;
}

long sys_sendmsg(int fd, const struct __k_msghdr *umsg, int flags)
{
	struct __k_msghdr m;
	struct __k_sockaddr_un to;
	struct __k_iovec *iov;
	struct file *f, **fds;
	int nfds, err;
	ssize_t ret;

	if ((err = sock_fd(fd, &f)) != 0)
		return err;
	if (copy_from_user(&m, umsg, sizeof(m)))
		return -EFAULT;
	if (m.msg_name && m.msg_namelen &&
	    (err = get_addr(m.msg_name, m.msg_namelen, &to)) != 0)
		return err;
	if ((err = get_iov(m.msg_iov, m.msg_iovlen, &iov)) != 0)
		return err;
	if ((err = get_rights(m.msg_control, m.msg_controllen, &fds,
	    &nfds)) != 0) {
		kfree(iov);
		return err;
	}
	struct iov_iter it = { iov, m.msg_iovlen, 0, 0 };
	ret = unix_send(f, &it, flags, fds, nfds,
	    m.msg_name && m.msg_namelen ? &to : NULL, m.msg_namelen);
	if (ret < 0) {
		/* Not sent: the descriptors stay with the caller. */
		for (int i = 0; i < nfds; i++)
			file_put(fds[i]);
		kfree(fds);
	}
	kfree(iov);
	return ret;
}

long sys_recvmsg(int fd, struct __k_msghdr *umsg, int flags)
{
	struct __k_msghdr m;
	struct __k_iovec *iov;
	struct unix_recv_info r;
	struct file *f;
	int err, passcred = 0;
	char optbuf[16];
	ssize_t ret;

	if ((err = sock_fd(fd, &f)) != 0)
		return err;
	if (copy_from_user(&m, umsg, sizeof(m)))
		return -EFAULT;
	if ((err = get_iov(m.msg_iov, m.msg_iovlen, &iov)) != 0)
		return err;
	if (unix_getsockopt(f, SO_PASSCRED, optbuf) > 0)
		memcpy(&passcred, optbuf, sizeof(passcred));

	/* How many descriptors the control buffer can take. */
	int room = (int)m.msg_controllen - (int)CMSG_HDR -
	    (passcred ? (int)(CMSG_HDR + sizeof(struct __k_ucred)) : 0);
	memset(&r, 0, sizeof(r));
	r.maxfds = room > 0 ? MIN(room / (int)sizeof(int), UNIX_MAX_FDS) : 0;
	if (r.maxfds && !(r.fds = kmalloc(r.maxfds * sizeof(int)))) {
		kfree(iov);
		return -ENOMEM;
	}

	struct iov_iter it = { iov, m.msg_iovlen, 0, 0 };
	ret = unix_recv(f, &it, flags, &r);
	kfree(iov);
	if (ret < 0) {
		kfree(r.fds);
		return ret;
	}

	/* Control data: credentials, then descriptors. */
	char ctl[CMSG_HDR + sizeof(struct __k_ucred) + CMSG_HDR];
	unsigned used = 0;
	int mflags = r.truncated ? MSG_TRUNC : 0;
	if (r.has_cred && m.msg_controllen >= CMSG_HDR +
	    sizeof(struct __k_ucred)) {
		struct __k_cmsghdr *c = (void *)ctl;
		c->cmsg_len = CMSG_HDR + sizeof(struct __k_ucred);
		c->cmsg_level = SOL_SOCKET;
		c->cmsg_type = SCM_CREDENTIALS;
		memcpy(c + 1, &r.cred, sizeof(r.cred));
		if (copy_to_user(m.msg_control, ctl, c->cmsg_len))
			err = -EFAULT;
		used = CMSG_ALIGN(c->cmsg_len);
	} else if (r.has_cred) {
		mflags |= MSG_CTRUNC;
	}
	if (r.nfds) {
		struct __k_cmsghdr c = {
			CMSG_HDR + r.nfds * sizeof(int), SOL_SOCKET, SCM_RIGHTS
		};
		if (copy_to_user((char *)m.msg_control + used, &c, CMSG_HDR) ||
		    copy_to_user((char *)m.msg_control + used + CMSG_HDR, r.fds,
		    r.nfds * sizeof(int)))
			err = -EFAULT;
		used += CMSG_ALIGN(c.cmsg_len);
	}
	if (r.ctrunc)
		mflags |= MSG_CTRUNC;
	kfree(r.fds);

	m.msg_controllen = used;
	m.msg_flags = mflags;
	if (m.msg_name) {
		unsigned len = MIN(m.msg_namelen, r.fromlen);
		if (r.fromlen && copy_to_user(m.msg_name, &r.from, len))
			err = -EFAULT;
		m.msg_namelen = r.fromlen;
	}
	if (copy_to_user(&umsg->msg_namelen, &m.msg_namelen,
	    sizeof(m) - offsetof(struct __k_msghdr, msg_namelen)) ||
	    copy_to_user(&umsg->msg_controllen, &m.msg_controllen,
	    sizeof(m.msg_controllen)) ||
	    copy_to_user(&umsg->msg_flags, &m.msg_flags, sizeof(m.msg_flags)))
		err = -EFAULT;
	return err ? err : ret;
}

static long rw_vec(int fd, const struct __k_iovec *uiov, int n, bool write)
{
	struct file *f = fd_get(fd);
	struct __k_iovec *iov;
	ssize_t done = 0, ret = 0;
	int err;

	if (!f)
		return -EBADF;
	if ((err = get_iov(uiov, n, &iov)) != 0)
		return err;
	if (unix_is_socket(f)) {
		struct iov_iter it = { iov, n, 0, 0 };
		struct unix_recv_info r;
		memset(&r, 0, sizeof(r));
		ret = write ? unix_send(f, &it, 0, NULL, 0, NULL, 0) :
		    unix_recv(f, &it, 0, &r);
		kfree(iov);
		return ret;
	}
	for (int i = 0; i < n; i++) {
		if (uaccess_ok(iov[i].iov_base, iov[i].iov_len, !write)) {
			ret = -EFAULT;
			break;
		}
		ret = write ? file_write(f, iov[i].iov_base, iov[i].iov_len) :
		    file_read(f, iov[i].iov_base, iov[i].iov_len);
		if (ret < 0)
			break;
		done += ret;
		if ((size_t)ret < iov[i].iov_len)
			break;
	}
	kfree(iov);
	return done ? done : ret;
}

long sys_readv(int fd, const struct __k_iovec *iov, int n)
{
	return rw_vec(fd, iov, n, false);
}

long sys_writev(int fd, const struct __k_iovec *iov, int n)
{
	return rw_vec(fd, iov, n, true);
}
