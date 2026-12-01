/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _SYS_STATVFS_H
#define _SYS_STATVFS_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#include <sys/types.h>
#include <abi/statvfs.h>

typedef __k_uint64	fsblkcnt_t;
typedef __k_uint64	fsfilcnt_t;

/* Layout matches struct __k_statvfs. */
struct statvfs {
	unsigned long	f_bsize;
	unsigned long	f_frsize;
	fsblkcnt_t	f_blocks;
	fsblkcnt_t	f_bfree;
	fsblkcnt_t	f_bavail;
	fsfilcnt_t	f_files;
	fsfilcnt_t	f_ffree;
	fsfilcnt_t	f_favail;
	unsigned long	f_fsid;
	unsigned long	f_flag;
	unsigned long	f_namemax;
};

int statvfs(const char *restrict path, struct statvfs *restrict buf);
int fstatvfs(int fd, struct statvfs *buf);

__END_DECLS

#endif
