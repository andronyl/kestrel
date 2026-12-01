/* SPDX-License-Identifier: BSD-2-Clause */
/* Traditional system parameters and helper macros. */
#ifndef _SYS_PARAM_H
#define _SYS_PARAM_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#include <limits.h>
#include <endian.h>

#define MAXPATHLEN	PATH_MAX
#ifndef MAXHOSTNAMELEN
#define MAXHOSTNAMELEN	64
#endif
#define MAXSYMLINKS	8
#define NOFILE		256
#define NGROUPS		32
#define NBBY		8
#define DEV_BSIZE	512

#ifndef MIN
#define MIN(a, b)	((a) < (b) ? (a) : (b))
#endif
#ifndef MAX
#define MAX(a, b)	((a) > (b) ? (a) : (b))
#endif
#define howmany(x, y)	(((x) + ((y) - 1)) / (y))
#define roundup(x, y)	(howmany(x, y) * (y))
#define powerof2(x)	((((x) - 1) & (x)) == 0)
#define nitems(a)	(sizeof(a) / sizeof((a)[0]))

__END_DECLS

#endif
