/* SPDX-License-Identifier: BSD-2-Clause */
/* Sockets: constants and structures shared by the kernel and libc. */
#ifndef _ABI_SOCKET_H
#define _ABI_SOCKET_H

#include <abi/types.h>

#define AF_UNSPEC	0
#define AF_UNIX		1
#define AF_INET		2
#define AF_INET6	10

#define SOCK_STREAM	1
#define SOCK_DGRAM	2
#define SOCK_RAW	3
#define SOCK_SEQPACKET	5
#define SOCK_TYPE_MASK	0xf
#define SOCK_NONBLOCK	0x800
#define SOCK_CLOEXEC	0x80000

#define SOL_SOCKET	1
#define SO_DEBUG	1
#define SO_REUSEADDR	2
#define SO_TYPE		3
#define SO_ERROR	4
#define SO_DONTROUTE	5
#define SO_BROADCAST	6
#define SO_SNDBUF	7
#define SO_RCVBUF	8
#define SO_KEEPALIVE	9
#define SO_OOBINLINE	10
#define SO_LINGER	13
#define SO_PASSCRED	16
#define SO_PEERCRED	17
#define SO_RCVLOWAT	18
#define SO_SNDLOWAT	19
#define SO_RCVTIMEO	20
#define SO_SNDTIMEO	21
#define SO_ACCEPTCONN	30
#define SO_PROTOCOL	38
#define SO_DOMAIN	39

#define SHUT_RD		0
#define SHUT_WR		1
#define SHUT_RDWR	2

#define MSG_OOB		0x1
#define MSG_PEEK	0x2
#define MSG_CTRUNC	0x8
#define MSG_TRUNC	0x20
#define MSG_DONTWAIT	0x40
#define MSG_EOR		0x80
#define MSG_WAITALL	0x100
#define MSG_NOSIGNAL	0x4000
#define MSG_CMSG_CLOEXEC 0x40000000

#define SCM_RIGHTS	1
#define SCM_CREDENTIALS	2

#define SOMAXCONN	128

/* ioctls on sockets (and other descriptors) */
#define FIONREAD	0x541b
#define FIONBIO		0x5421
#define FIONCLEX	0x5450
#define FIOCLEX		0x5451
#define SIOCGIFCONF	0x8912	/* list network interfaces: there are none */

struct __k_iovec {
	void		*iov_base;
	__k_uint32	iov_len;
};

struct __k_msghdr {
	void		*msg_name;
	__k_uint32	msg_namelen;
	struct __k_iovec *msg_iov;
	__k_int32	msg_iovlen;
	void		*msg_control;
	__k_uint32	msg_controllen;
	__k_int32	msg_flags;
};

struct __k_cmsghdr {
	__k_uint32	cmsg_len;	/* header and data, unpadded */
	__k_int32	cmsg_level;
	__k_int32	cmsg_type;
};

struct __k_ucred {
	__k_pid_t	pid;
	__k_uid_t	uid;
	__k_gid_t	gid;
};

#define __K_UNIX_PATH_MAX	108

struct __k_sockaddr_un {
	unsigned short	sun_family;
	char		sun_path[__K_UNIX_PATH_MAX];
};

struct __k_linger {
	__k_int32	l_onoff;
	__k_int32	l_linger;
};

#define __K_IOV_MAX	1024

#endif
