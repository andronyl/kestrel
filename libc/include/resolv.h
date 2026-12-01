/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * The DNS resolver.  Kestrel has no network, so queries always fail
 * (h_errno is TRY_AGAIN); the name compression helpers work.
 */
#ifndef _RESOLV_H
#define _RESOLV_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#include <arpa/nameser.h>
#include <netinet/in.h>

#define MAXNS		3
#define MAXDNSRCH	6

struct __res_state {
	int		retrans;
	int		retry;
	unsigned long	options;
	int		nscount;
	struct sockaddr_in nsaddr_list[MAXNS];
	unsigned short	id;
	char		*dnsrch[MAXDNSRCH + 1];
	char		defdname[256];
	int		res_h_errno;
};
typedef struct __res_state *res_state;

#define RES_INIT	0x1
#define RES_DEBUG	0x2
#define RES_RECURSE	0x40
#define RES_DEFNAMES	0x80
#define RES_DNSRCH	0x200
#define RES_DEFAULT	(RES_RECURSE | RES_DEFNAMES | RES_DNSRCH)

extern struct __res_state _res;

int res_init(void);
int res_query(const char *name, int class, int type, unsigned char *answer,
    int anslen);
int res_search(const char *name, int class, int type,
    unsigned char *answer, int anslen);
int res_ninit(res_state state);
void res_nclose(res_state state);
void res_ndestroy(res_state state);
int res_nquery(res_state state, const char *name, int class, int type,
    unsigned char *answer, int anslen);
int res_nsearch(res_state state, const char *name, int class, int type,
    unsigned char *answer, int anslen);
int dn_expand(const unsigned char *msg, const unsigned char *eom,
    const unsigned char *src, char *dst, int dstsize);
int dn_skipname(const unsigned char *src, const unsigned char *eom);

__END_DECLS

#endif
