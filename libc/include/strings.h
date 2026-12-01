/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _STRINGS_H
#define _STRINGS_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#include <stddef.h>

int strcasecmp(const char *a, const char *b);
int strncasecmp(const char *a, const char *b, size_t n);
int ffs(int i);

__END_DECLS

#endif
