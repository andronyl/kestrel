/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _ABI_UTSNAME_H
#define _ABI_UTSNAME_H

#define __K_UTSLEN	65

struct __k_utsname {
	char	sysname[__K_UTSLEN];
	char	nodename[__K_UTSLEN];
	char	release[__K_UTSLEN];
	char	version[__K_UTSLEN];
	char	machine[__K_UTSLEN];
};

#endif
