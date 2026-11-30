/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _ABI_RESOURCE_H
#define _ABI_RESOURCE_H

#include <abi/types.h>

#define RLIMIT_CPU	0	/* seconds of CPU time */
#define RLIMIT_FSIZE	1	/* largest file a process may create */
#define RLIMIT_DATA	2	/* size of the heap */
#define RLIMIT_STACK	3	/* size of the stack */
#define RLIMIT_CORE	4	/* core file size (no core files are written) */
#define RLIMIT_NPROC	5	/* processes per real user id */
#define RLIMIT_NOFILE	6	/* one more than the highest descriptor */
#define RLIMIT_AS	7	/* address space (accepted, not enforced) */
#define RLIM_NLIMITS	8

#define RLIM_INFINITY	(~(__k_uint64)0)

struct __k_rlimit {
	__k_uint64	rlim_cur;
	__k_uint64	rlim_max;
};

#define RUSAGE_SELF	0
#define RUSAGE_CHILDREN	(-1)

struct __k_timeval {
	__k_time_t	tv_sec;
	__k_int32	tv_usec;
	__k_int32	__pad;
};

/* Only the times are maintained; the other fields read as zero. */
struct __k_rusage {
	struct __k_timeval ru_utime;
	struct __k_timeval ru_stime;
	long	ru_maxrss, ru_ixrss, ru_idrss, ru_isrss;
	long	ru_minflt, ru_majflt, ru_nswap;
	long	ru_inblock, ru_oublock, ru_msgsnd, ru_msgrcv;
	long	ru_nsignals, ru_nvcsw, ru_nivcsw;
};

#endif
