/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _SYS_UTSNAME_H
#define _SYS_UTSNAME_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#include <abi/utsname.h>

struct utsname {
	char	sysname[__K_UTSLEN];
	char	nodename[__K_UTSLEN];
	char	release[__K_UTSLEN];
	char	version[__K_UTSLEN];
	char	machine[__K_UTSLEN];
};

int uname(struct utsname *buf);

__END_DECLS

#endif
