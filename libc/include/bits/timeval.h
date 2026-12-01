/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _BITS_TIMEVAL_H
#define _BITS_TIMEVAL_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#include <sys/types.h>

/* Layout matches struct __k_timeval. */
struct timeval {
	time_t		tv_sec;
	suseconds_t	tv_usec;
	long		__reserved;
};

__END_DECLS

#endif
