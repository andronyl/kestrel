/* SPDX-License-Identifier: BSD-2-Clause */
/* Network interface names.  Kestrel has no network stack, and so no
 * interfaces: the lookups below always come back empty. */
#ifndef _NET_IF_H
#define _NET_IF_H

#define IF_NAMESIZE	16

struct if_nameindex {
	unsigned	if_index;
	char		*if_name;
};

unsigned if_nametoindex(const char *name);
char *if_indextoname(unsigned index, char *name);
struct if_nameindex *if_nameindex(void);
void if_freenameindex(struct if_nameindex *ptr);

#endif
