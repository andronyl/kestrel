/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _SYS_RESOURCE_H
#define _SYS_RESOURCE_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#include <sys/types.h>
#include <bits/timeval.h>
#include <abi/resource.h>

typedef __k_uint64	rlim_t;

#define RLIM_SAVED_MAX	RLIM_INFINITY
#define RLIM_SAVED_CUR	RLIM_INFINITY

#define PRIO_PROCESS	0
#define PRIO_PGRP	1
#define PRIO_USER	2

struct rlimit {
	rlim_t	rlim_cur;
	rlim_t	rlim_max;
};

/* Layout matches struct __k_rusage. */
struct rusage {
	struct timeval ru_utime;
	struct timeval ru_stime;
	long	ru_maxrss, ru_ixrss, ru_idrss, ru_isrss;
	long	ru_minflt, ru_majflt, ru_nswap;
	long	ru_inblock, ru_oublock, ru_msgsnd, ru_msgrcv;
	long	ru_nsignals, ru_nvcsw, ru_nivcsw;
};

int getrlimit(int resource, struct rlimit *rl);
int setrlimit(int resource, const struct rlimit *rl);
int getrusage(int who, struct rusage *ru);
int getpriority(int which, id_t who);
int setpriority(int which, id_t who, int prio);

__END_DECLS

#endif
