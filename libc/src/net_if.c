/* SPDX-License-Identifier: BSD-2-Clause */
/* Network interfaces: there are none, since there is no network stack. */
#include <errno.h>
#include <net/if.h>
#include <stddef.h>

unsigned if_nametoindex(const char *name)
{
	(void)name;
	errno = ENXIO;
	return 0;
}

char *if_indextoname(unsigned index, char *name)
{
	(void)index, (void)name;
	errno = ENXIO;
	return NULL;
}

/* An empty list: just the terminating entry. */
struct if_nameindex *if_nameindex(void)
{
	static struct if_nameindex none = { 0, NULL };

	return &none;
}

void if_freenameindex(struct if_nameindex *ptr)
{
	(void)ptr;
}
