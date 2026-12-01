/* SPDX-License-Identifier: BSD-2-Clause */
/* The IPv4 header (RFC 791), for programs that build or read one. */
#ifndef _NETINET_IP_H
#define _NETINET_IP_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#include <netinet/in.h>
#include <stdint.h>

#define IPVERSION	4
#define IP_MAXPACKET	65535

struct ip {
	uint8_t		ip_hl:4, ip_v:4;	/* header length (words), version */
	uint8_t		ip_tos;
	uint16_t	ip_len;
	uint16_t	ip_id;
	uint16_t	ip_off;
#define IP_RF		0x8000
#define IP_DF		0x4000
#define IP_MF		0x2000
#define IP_OFFMASK	0x1fff
	uint8_t		ip_ttl;
	uint8_t		ip_p;
	uint16_t	ip_sum;
	struct in_addr	ip_src, ip_dst;
};

/* Type of service. */
#define IPTOS_TOS_MASK		0x1e
#define IPTOS_LOWDELAY		0x10
#define IPTOS_THROUGHPUT	0x08
#define IPTOS_RELIABILITY	0x04
#define IPTOS_MINCOST		0x02
#define IPTOS_ECN_MASK		0x03

#define MAXTTL		255
#define IPDEFTTL	64

__END_DECLS

#endif
