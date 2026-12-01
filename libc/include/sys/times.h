/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _SYS_TIMES_H
#define _SYS_TIMES_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#include <sys/types.h>

struct tms {
	clock_t	tms_utime;
	clock_t	tms_stime;
	clock_t	tms_cutime;
	clock_t	tms_cstime;
};

clock_t times(struct tms *buf);

__END_DECLS

#endif
