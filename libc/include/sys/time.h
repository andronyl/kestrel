/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _SYS_TIME_H
#define _SYS_TIME_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#include <sys/select.h>
#include <sys/types.h>
#include <bits/timeval.h>

struct timezone {
	int	tz_minuteswest;
	int	tz_dsttime;
};

int gettimeofday(struct timeval *restrict tv, void *restrict tz);
int utimes(const char *path, const struct timeval times[2]);

#define timerisset(t)	((t)->tv_sec || (t)->tv_usec)
#define timerclear(t)	((t)->tv_sec = (t)->tv_usec = 0)
#define timercmp(a, b, op) ((a)->tv_sec == (b)->tv_sec ?		\
	(a)->tv_usec op (b)->tv_usec : (a)->tv_sec op (b)->tv_sec)

__END_DECLS

#endif
