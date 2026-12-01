/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * Character set conversion between UTF-8, UTF-16, UTF-32 (each in either
 * byte order), ASCII, ISO-8859-1 and Windows-1252.
 */
#ifndef _ICONV_H
#define _ICONV_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#include <stddef.h>

typedef struct __iconv *iconv_t;

iconv_t iconv_open(const char *to, const char *from);
size_t iconv(iconv_t cd, char **restrict in, size_t *restrict inleft,
    char **restrict out, size_t *restrict outleft);
int iconv_close(iconv_t cd);

__END_DECLS

#endif
