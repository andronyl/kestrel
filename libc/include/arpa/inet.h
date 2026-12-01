/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _ARPA_INET_H
#define _ARPA_INET_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#include <netinet/in.h>

in_addr_t inet_addr(const char *s);
char *inet_ntoa(struct in_addr in);
int inet_aton(const char *s, struct in_addr *in);
const char *inet_ntop(int af, const void *restrict src, char *restrict dst,
    socklen_t size);
int inet_pton(int af, const char *restrict src, void *restrict dst);

__END_DECLS

#endif
