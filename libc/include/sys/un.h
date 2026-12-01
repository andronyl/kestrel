/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _SYS_UN_H
#define _SYS_UN_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#include <sys/socket.h>

struct sockaddr_un {
	sa_family_t	sun_family;
	char		sun_path[108];
};

#define SUN_LEN(s)	(sizeof(sa_family_t) + __builtin_strlen((s)->sun_path))

__END_DECLS

#endif
