/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _SYS_INOTIFY_H
#define _SYS_INOTIFY_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#include <stdint.h>
#include <abi/inotify.h>

/* The same layout as the kernel's struct __k_inotify_event. */
struct inotify_event {
	int		wd;
	uint32_t	mask;
	uint32_t	cookie;
	uint32_t	len;		/* of name, padded with NULs */
	char		name[];
};

int inotify_init(void);
int inotify_init1(int flags);
int inotify_add_watch(int fd, const char *path, uint32_t mask);
int inotify_rm_watch(int fd, int wd);

__END_DECLS

#endif
