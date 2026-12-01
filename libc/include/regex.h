/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _REGEX_H
#define _REGEX_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#include <stddef.h>
#include <sys/types.h>

typedef ssize_t regoff_t;

typedef struct {
	size_t	re_nsub;
	void	*__prog;
	int	__cflags;
} regex_t;

typedef struct {
	regoff_t rm_so;
	regoff_t rm_eo;
} regmatch_t;

/* regcomp() flags */
#define REG_EXTENDED	0x1
#define REG_ICASE	0x2
#define REG_NOSUB	0x4
#define REG_NEWLINE	0x8

/* regexec() flags */
#define REG_NOTBOL	0x1
#define REG_NOTEOL	0x2

/* Errors */
#define REG_NOMATCH	1
#define REG_BADPAT	2
#define REG_ECOLLATE	3
#define REG_ECTYPE	4
#define REG_EESCAPE	5
#define REG_ESUBREG	6
#define REG_EBRACK	7
#define REG_EPAREN	8
#define REG_EBRACE	9
#define REG_BADBR	10
#define REG_ERANGE	11
#define REG_ESPACE	12
#define REG_BADRPT	13

int regcomp(regex_t *restrict re, const char *restrict pattern, int cflags);
int regexec(const regex_t *restrict re, const char *restrict s,
    size_t nmatch, regmatch_t *restrict pmatch, int eflags);
size_t regerror(int err, const regex_t *restrict re, char *restrict buf,
    size_t size);
void regfree(regex_t *re);

__END_DECLS

#endif
