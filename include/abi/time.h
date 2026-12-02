/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _ABI_TIME_H
#define _ABI_TIME_H

#include <abi/types.h>

struct __k_timespec {
	__k_time_t	tv_sec;
	__k_int32	tv_nsec;
	__k_int32	__pad;
};

/* As libc's struct timeval: a 64-bit time_t, then microseconds. */
struct __k_timeval {
	__k_time_t	tv_sec;
	__k_int32	tv_usec;
	__k_int32	__pad;
};

/* Interval timers: setitimer() and getitimer(). */
struct __k_itimerval {
	struct __k_timeval it_interval;
	struct __k_timeval it_value;
};

#define ITIMER_REAL	0	/* real time; SIGALRM */
#define ITIMER_VIRTUAL	1	/* time running in user mode; SIGVTALRM */
#define ITIMER_PROF	2	/* time running at all; SIGPROF */

struct __k_tms {
	__k_int32	tms_utime;
	__k_int32	tms_stime;
	__k_int32	tms_cutime;
	__k_int32	tms_cstime;
};

#define CLOCK_REALTIME		0
#define CLOCK_MONOTONIC		1
#define CLOCK_PROCESS_CPUTIME_ID 2
#define CLOCK_BOOTTIME		7	/* the same as CLOCK_MONOTONIC: no suspend */

/* Resolution of times() and of the scheduler tick. */
#define __K_CLK_TCK		100

#define UTIME_NOW	((1 << 30) - 1)
#define UTIME_OMIT	((1 << 30) - 2)

#endif
