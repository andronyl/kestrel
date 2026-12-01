/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _GETOPT_H
#define _GETOPT_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#include <unistd.h>	/* getopt, optarg, optind, opterr, optopt */

struct option {
	const char	*name;
	int		has_arg;
	int		*flag;
	int		val;
};

#define no_argument		0
#define required_argument	1
#define optional_argument	2

int getopt_long(int argc, char *const argv[], const char *optstring,
    const struct option *opts, int *index);
int getopt_long_only(int argc, char *const argv[], const char *optstring,
    const struct option *opts, int *index);

__END_DECLS

#endif
