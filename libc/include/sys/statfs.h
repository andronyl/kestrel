/* SPDX-License-Identifier: BSD-2-Clause */
/* statfs() and fstatfs(), as Linux has them. */
#ifndef _SYS_STATFS_H
#define _SYS_STATFS_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#include <sys/types.h>
#include <abi/statvfs.h>

typedef struct {
	int	__val[2];
} fsid_t;

/* Layout matches struct __k_statfs. */
struct statfs {
	unsigned long	f_type;
	unsigned long	f_bsize;
	__k_uint64	f_blocks;
	__k_uint64	f_bfree;
	__k_uint64	f_bavail;
	__k_uint64	f_files;
	__k_uint64	f_ffree;
	fsid_t		f_fsid;
	unsigned long	f_namelen;
	unsigned long	f_frsize;
	unsigned long	f_flags;
	unsigned long	f_spare[4];
};

int statfs(const char *path, struct statfs *buf);
int fstatfs(int fd, struct statfs *buf);

__END_DECLS

#endif
