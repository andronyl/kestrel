/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _ABI_POLL_H
#define _ABI_POLL_H

#define POLLIN		0x001
#define POLLPRI		0x002
#define POLLOUT		0x004
#define POLLERR		0x008
#define POLLHUP		0x010
#define POLLNVAL	0x020
#define POLLRDNORM	0x040
#define POLLRDBAND	0x080
#define POLLWRNORM	0x100
#define POLLWRBAND	0x200

struct __k_pollfd {
	int	fd;
	short	events;
	short	revents;
};

#endif
