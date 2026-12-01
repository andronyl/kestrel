/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _SYS_SELECT_H
#define _SYS_SELECT_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#include <signal.h>
#include <sys/types.h>
#include <time.h>
#include <bits/timeval.h>

#define FD_SETSIZE	1024

typedef unsigned long fd_mask;
#define NFDBITS		(8 * (int)sizeof(fd_mask))

typedef struct {
	fd_mask		fds_bits[FD_SETSIZE / (8 * sizeof(fd_mask))];
} fd_set;

#define __FD_WORD(fd)	((fd) / (8 * sizeof(unsigned long)))
#define __FD_BIT(fd)	(1UL << ((fd) % (8 * sizeof(unsigned long))))

#define FD_ZERO(s)	do {						\
		for (unsigned __i = 0; __i < sizeof((s)->fds_bits) /	\
		    sizeof((s)->fds_bits[0]); __i++)			\
			(s)->fds_bits[__i] = 0;				\
	} while (0)
#define FD_SET(fd, s)	((s)->fds_bits[__FD_WORD(fd)] |= __FD_BIT(fd))
#define FD_CLR(fd, s)	((s)->fds_bits[__FD_WORD(fd)] &= ~__FD_BIT(fd))
#define FD_ISSET(fd, s)	(!!((s)->fds_bits[__FD_WORD(fd)] & __FD_BIT(fd)))

int select(int nfds, fd_set *restrict rd, fd_set *restrict wr,
    fd_set *restrict ex, struct timeval *restrict timeout);
int pselect(int nfds, fd_set *restrict rd, fd_set *restrict wr,
    fd_set *restrict ex, const struct timespec *restrict timeout,
    const sigset_t *restrict mask);

__END_DECLS

#endif
