/* SPDX-License-Identifier: BSD-2-Clause */
/* TCP socket options.  There is no TCP: these exist so programs build. */
#ifndef _NETINET_TCP_H
#define _NETINET_TCP_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#define TCP_NODELAY	1
#define TCP_MAXSEG	2
#define TCP_KEEPIDLE	4
#define TCP_KEEPINTVL	5
#define TCP_KEEPCNT	6

__END_DECLS

#endif
