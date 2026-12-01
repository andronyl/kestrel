/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _SCHED_H
#define _SCHED_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#include <sys/types.h>
#include <time.h>

/* One scheduling policy: round robin, with no priorities. */
#define SCHED_OTHER	0
#define SCHED_FIFO	1
#define SCHED_RR	2

struct sched_param {
	int	sched_priority;
};

int sched_yield(void);
int sched_get_priority_max(int policy);
int sched_get_priority_min(int policy);

__END_DECLS

#endif
