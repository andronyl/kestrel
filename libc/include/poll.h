/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _POLL_H
#define _POLL_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#include <abi/poll.h>

typedef unsigned int nfds_t;

/* Layout matches struct __k_pollfd. */
struct pollfd {
	int	fd;
	short	events;
	short	revents;
};

int poll(struct pollfd fds[], nfds_t nfds, int timeout);

__END_DECLS

#endif
