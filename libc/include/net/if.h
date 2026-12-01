/* SPDX-License-Identifier: BSD-2-Clause */
/* Network interface names.  Kestrel has no network stack, and so no
 * interfaces: the lookups below always come back empty. */
#ifndef _NET_IF_H
#define _NET_IF_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#include <sys/socket.h>

#define IF_NAMESIZE	16
#define IFNAMSIZ	IF_NAMESIZE

#define IFF_UP		0x1
#define IFF_BROADCAST	0x2
#define IFF_LOOPBACK	0x8
#define IFF_POINTOPOINT	0x10
#define IFF_RUNNING	0x40
#define IFF_MULTICAST	0x1000

struct ifreq {
	char	ifr_name[IFNAMSIZ];
	union {
		struct sockaddr	ifru_addr;
		struct sockaddr	ifru_broadaddr;
		struct sockaddr	ifru_netmask;
		short		ifru_flags;
		int		ifru_ivalue;
		int		ifru_mtu;
	} ifr_ifru;
};
#define ifr_addr	ifr_ifru.ifru_addr
#define ifr_broadaddr	ifr_ifru.ifru_broadaddr
#define ifr_netmask	ifr_ifru.ifru_netmask
#define ifr_flags	ifr_ifru.ifru_flags
#define ifr_ifindex	ifr_ifru.ifru_ivalue
#define ifr_mtu		ifr_ifru.ifru_mtu

/* SIOCGIFCONF lists the interfaces: here, none. */
struct ifconf {
	int	ifc_len;
	union {
		char		*ifcu_buf;
		struct ifreq	*ifcu_req;
	} ifc_ifcu;
};
#define ifc_buf		ifc_ifcu.ifcu_buf
#define ifc_req		ifc_ifcu.ifcu_req

#define SIOCGIFCONF	0x8912
#define SIOCGIFFLAGS	0x8913
#define SIOCGIFADDR	0x8915

struct if_nameindex {
	unsigned	if_index;
	char		*if_name;
};

unsigned if_nametoindex(const char *name);
char *if_indextoname(unsigned index, char *name);
struct if_nameindex *if_nameindex(void);
void if_freenameindex(struct if_nameindex *ptr);

__END_DECLS

#endif
