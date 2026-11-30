/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _NETINET_IN_H
#define _NETINET_IN_H

#include <stdint.h>
#include <sys/socket.h>

typedef uint16_t	in_port_t;
typedef uint32_t	in_addr_t;

struct in_addr {
	in_addr_t	s_addr;
};

struct in6_addr {
	union {
		uint8_t		__s6_addr[16];
		uint16_t	__s6_addr16[8];
		uint32_t	__s6_addr32[4];
	} __in6_u;
};
#define s6_addr		__in6_u.__s6_addr

struct sockaddr_in {
	sa_family_t	sin_family;
	in_port_t	sin_port;
	struct in_addr	sin_addr;
	unsigned char	sin_zero[8];
};

struct sockaddr_in6 {
	sa_family_t	sin6_family;
	in_port_t	sin6_port;
	uint32_t	sin6_flowinfo;
	struct in6_addr	sin6_addr;
	uint32_t	sin6_scope_id;
};

#define IPPROTO_IP	0
#define IPPROTO_ICMP	1
#define IPPROTO_TCP	6
#define IPPROTO_UDP	17
#define IPPROTO_IPV6	41
#define IPPROTO_RAW	255

#define INADDR_ANY		((in_addr_t)0x00000000)
#define INADDR_BROADCAST	((in_addr_t)0xffffffff)
#define INADDR_NONE		((in_addr_t)0xffffffff)
#define INADDR_LOOPBACK		((in_addr_t)0x7f000001)

#define INET_ADDRSTRLEN		16
#define INET6_ADDRSTRLEN	46

#define IN6ADDR_ANY_INIT	{ { { 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0 } } }
#define IN6ADDR_LOOPBACK_INIT	{ { { 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1 } } }

#define IN6_IS_ADDR_UNSPECIFIED(a) \
	((a)->__in6_u.__s6_addr32[0] == 0 && (a)->__in6_u.__s6_addr32[1] == 0 && \
	 (a)->__in6_u.__s6_addr32[2] == 0 && (a)->__in6_u.__s6_addr32[3] == 0)
#define IN6_IS_ADDR_LOOPBACK(a) \
	((a)->__in6_u.__s6_addr32[0] == 0 && (a)->__in6_u.__s6_addr32[1] == 0 && \
	 (a)->__in6_u.__s6_addr32[2] == 0 && \
	 (a)->__in6_u.__s6_addr32[3] == __builtin_bswap32(1))
#define IN6_IS_ADDR_V4MAPPED(a) \
	((a)->__in6_u.__s6_addr32[0] == 0 && (a)->__in6_u.__s6_addr32[1] == 0 && \
	 (a)->__in6_u.__s6_addr32[2] == __builtin_bswap32(0xffff))
#define IN6_IS_ADDR_V4COMPAT(a) \
	((a)->__in6_u.__s6_addr32[0] == 0 && (a)->__in6_u.__s6_addr32[1] == 0 && \
	 (a)->__in6_u.__s6_addr32[2] == 0 && \
	 __builtin_bswap32((a)->__in6_u.__s6_addr32[3]) > 1)
#define IN6_IS_ADDR_LINKLOCAL(a) \
	((a)->s6_addr[0] == 0xfe && ((a)->s6_addr[1] & 0xc0) == 0x80)
#define IN6_IS_ADDR_SITELOCAL(a) \
	((a)->s6_addr[0] == 0xfe && ((a)->s6_addr[1] & 0xc0) == 0xc0)
#define IN6_IS_ADDR_MULTICAST(a)	((a)->s6_addr[0] == 0xff)
#define IN_LOOPBACKNET		127

extern const struct in6_addr in6addr_any;
extern const struct in6_addr in6addr_loopback;

/* x86 is little-endian; network order is big-endian. */
#define htons(x)	((uint16_t)__builtin_bswap16(x))
#define ntohs(x)	((uint16_t)__builtin_bswap16(x))
#define htonl(x)	((uint32_t)__builtin_bswap32(x))
#define ntohl(x)	((uint32_t)__builtin_bswap32(x))

#endif
