/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _SYS_RANDOM_H
#define _SYS_RANDOM_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#include <sys/types.h>

#define GRND_NONBLOCK	0x1
#define GRND_RANDOM	0x2

ssize_t getrandom(void *buf, size_t len, unsigned flags);
int getentropy(void *buf, size_t len);

__END_DECLS

#endif
