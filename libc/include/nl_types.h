/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _NL_TYPES_H
#define _NL_TYPES_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#define NL_SETD		1
#define NL_CAT_LOCALE	1

typedef void *nl_catd;
typedef int nl_item;

nl_catd catopen(const char *name, int flag);
char *catgets(nl_catd catd, int set, int msg, const char *s);
int catclose(nl_catd catd);

__END_DECLS

#endif
