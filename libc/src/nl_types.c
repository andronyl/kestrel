/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * XSI message catalogs.  Kestrel has no catalog files (programs are in
 * English, the C locale's language), so catopen never finds one and
 * catgets always gives back the default string.
 */
#include <errno.h>
#include <nl_types.h>

nl_catd catopen(const char *name, int flag)
{
	(void)name;
	(void)flag;
	errno = ENOENT;
	return (nl_catd)-1;
}

char *catgets(nl_catd catd, int set, int msg, const char *s)
{
	(void)catd;
	(void)set;
	(void)msg;
	errno = EBADF;
	return (char *)s;
}

int catclose(nl_catd catd)
{
	(void)catd;
	errno = EBADF;
	return -1;
}
