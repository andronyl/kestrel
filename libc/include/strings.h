/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _STRINGS_H
#define _STRINGS_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#include <stddef.h>

int strcasecmp(const char *a, const char *b);
int strncasecmp(const char *a, const char *b, size_t n);
int ffs(int i);

/* The old BSD names for memmove, memset, memcmp, strchr and strrchr. */
void bcopy(const void *src, void *dst, size_t n);
void bzero(void *s, size_t n);
int bcmp(const void *a, const void *b, size_t n);
char *index(const char *s, int c);
char *rindex(const char *s, int c);

__END_DECLS

#endif
