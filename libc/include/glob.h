/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _GLOB_H
#define _GLOB_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#include <stddef.h>

typedef struct {
	size_t	gl_pathc;	/* paths matched */
	char	**gl_pathv;	/* the paths, after gl_offs NULLs */
	size_t	gl_offs;	/* NULL slots to reserve at the start */
	int	__flags;
} glob_t;

/* POSIX flags */
#define GLOB_ERR	0x0001	/* stop at a directory that cannot be read */
#define GLOB_MARK	0x0002	/* append / to directories */
#define GLOB_NOSORT	0x0004
#define GLOB_DOOFFS	0x0008	/* reserve gl_offs slots */
#define GLOB_NOCHECK	0x0010	/* no match: return the pattern */
#define GLOB_APPEND	0x0020	/* add to the results of an earlier call */
#define GLOB_NOESCAPE	0x0040	/* backslash is an ordinary character */
/* Extensions, as BSD and glibc have them */
#define GLOB_PERIOD	0x0080	/* wildcards may match a leading . */
#define GLOB_BRACE	0x0400	/* {a,b} alternatives */
#define GLOB_NOMAGIC	0x0800	/* like NOCHECK, if the pattern has no magic */
#define GLOB_TILDE	0x1000	/* ~ and ~user */
#define GLOB_ONLYDIR	0x2000	/* directories only (a hint) */

/* Errors */
#define GLOB_NOSPACE	1
#define GLOB_ABORTED	2
#define GLOB_NOMATCH	3

int glob(const char *restrict pattern, int flags,
    int (*errfunc)(const char *path, int err), glob_t *restrict g);
void globfree(glob_t *g);

__END_DECLS

#endif
