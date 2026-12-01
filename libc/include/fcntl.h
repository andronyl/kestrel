/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _FCNTL_H
#define _FCNTL_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#include <sys/types.h>
#include <abi/fcntl.h>


/* Layout matches struct __k_flock. */
struct flock {
	short	l_type;
	short	l_whence;
	off_t	l_start;
	off_t	l_len;
	pid_t	l_pid;
};

int open(const char *path, int flags, ...);
int creat(const char *path, mode_t mode);
int fcntl(int fd, int cmd, ...);
int openat(int dirfd, const char *path, int flags, ...);

int posix_fallocate(int fd, off_t off, off_t len);

__END_DECLS

#endif
