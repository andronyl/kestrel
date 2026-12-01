/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _UTIME_H
#define _UTIME_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#include <sys/types.h>

struct utimbuf {
	time_t	actime;
	time_t	modtime;
};

int utime(const char *path, const struct utimbuf *times);

__END_DECLS

#endif
