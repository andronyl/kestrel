/* SPDX-License-Identifier: BSD-2-Clause */
/* A stream's buffer and state, as Solaris, glibc and musl expose them. */
#ifndef _STDIO_EXT_H
#define _STDIO_EXT_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#include <stdio.h>

#define FSETLOCKING_QUERY	0
#define FSETLOCKING_INTERNAL	1
#define FSETLOCKING_BYCALLER	2

size_t __fbufsize(FILE *f);
int __freading(FILE *f);
int __fwriting(FILE *f);
int __freadable(FILE *f);
int __fwritable(FILE *f);
int __flbf(FILE *f);
size_t __fpending(FILE *f);
void _flushlbf(void);
int __fsetlocking(FILE *f, int type);
void __fpurge(FILE *f);
/* musl's additions, which gnulib also uses */
size_t __freadahead(FILE *f);
const char *__freadptr(FILE *f, size_t *size);
void __freadptrinc(FILE *f, size_t n);
void __fseterr(FILE *f);

__END_DECLS

#endif
