/* SPDX-License-Identifier: BSD-2-Clause */
/* poll(), and select() on top of it. */
#include <errno.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <sys/select.h>

#include "internal.h"

int poll(struct pollfd fds[], nfds_t nfds, int timeout)
{
	return __SC3(poll, fds, nfds, timeout);
}

static int select_ms(const struct timeval *tv)
{
	if (!tv)
		return -1;
	long long ms = tv->tv_sec * 1000LL + (tv->tv_usec + 999) / 1000;
	return ms > INT_MAX ? INT_MAX : (int)ms;
}

static int do_select(int nfds, fd_set *rd, fd_set *wr, fd_set *ex,
    int timeout_ms)
{
	struct pollfd pfds[FD_SETSIZE];
	int n = 0;

	if (nfds < 0 || nfds > FD_SETSIZE) {
		errno = EINVAL;
		return -1;
	}
	for (int fd = 0; fd < nfds; fd++) {
		short ev = 0;
		if (rd && FD_ISSET(fd, rd))
			ev |= POLLIN;
		if (wr && FD_ISSET(fd, wr))
			ev |= POLLOUT;
		if (ex && FD_ISSET(fd, ex))
			ev |= POLLPRI;
		if (ev) {
			pfds[n].fd = fd;
			pfds[n].events = ev;
			n++;
		}
	}

	int r = poll(pfds, n, timeout_ms);
	if (r < 0)
		return -1;

	int count = 0;
	if (rd)
		FD_ZERO(rd);
	if (wr)
		FD_ZERO(wr);
	if (ex)
		FD_ZERO(ex);
	for (int i = 0; i < n; i++) {
		short re = pfds[i].revents;
		if (re & POLLNVAL) {
			errno = EBADF;
			return -1;
		}
		/* An error or hangup makes a descriptor "ready" for reading. */
		if (rd && (re & (POLLIN | POLLHUP | POLLERR))) {
			FD_SET(pfds[i].fd, rd);
			count++;
		}
		if (wr && (re & (POLLOUT | POLLERR))) {
			FD_SET(pfds[i].fd, wr);
			count++;
		}
		if (ex && (re & POLLPRI)) {
			FD_SET(pfds[i].fd, ex);
			count++;
		}
	}
	return count;
}

int select(int nfds, fd_set *restrict rd, fd_set *restrict wr,
    fd_set *restrict ex, struct timeval *restrict tv)
{
	return do_select(nfds, rd, wr, ex, select_ms(tv));
}

/*
 * The mask change and the wait are two system calls, so a signal that
 * arrives between them is not seen until the wait ends.  Programs that
 * depend on pselect()'s atomicity should use a self-pipe instead.
 */
int pselect(int nfds, fd_set *restrict rd, fd_set *restrict wr,
    fd_set *restrict ex, const struct timespec *restrict ts,
    const sigset_t *restrict mask)
{
	sigset_t old;
	int ms = -1, r;

	if (ts) {
		long long v = ts->tv_sec * 1000LL + (ts->tv_nsec + 999999) / 1000000;
		ms = v > INT_MAX ? INT_MAX : (int)v;
	}
	if (mask)
		sigprocmask(SIG_SETMASK, mask, &old);
	r = do_select(nfds, rd, wr, ex, ms);
	if (mask) {
		int e = errno;
		sigprocmask(SIG_SETMASK, &old, NULL);
		errno = e;
	}
	return r;
}
