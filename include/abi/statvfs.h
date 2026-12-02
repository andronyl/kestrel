/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _ABI_STATVFS_H
#define _ABI_STATVFS_H

#include <abi/types.h>

#define ST_RDONLY	0x1
#define ST_NOSUID	0x2

struct __k_statvfs {
	__k_uint32	f_bsize;
	__k_uint32	f_frsize;
	__k_uint64	f_blocks;
	__k_uint64	f_bfree;
	__k_uint64	f_bavail;
	__k_uint64	f_files;
	__k_uint64	f_ffree;
	__k_uint64	f_favail;
	__k_uint32	f_fsid;
	__k_uint32	f_flag;
	__k_uint32	f_namemax;
};

/*
 * statfs() and fstatfs(): the same counts in Linux's layout, with the
 * file system's type as Linux's magic numbers name it.
 */
struct __k_statfs {
	__k_uint32	f_type;
	__k_uint32	f_bsize;
	__k_uint64	f_blocks;
	__k_uint64	f_bfree;
	__k_uint64	f_bavail;
	__k_uint64	f_files;
	__k_uint64	f_ffree;
	int		f_fsid[2];
	__k_uint32	f_namelen;
	__k_uint32	f_frsize;
	__k_uint32	f_flags;
	__k_uint32	f_spare[4];
};

#define TMPFS_MAGIC		0x01021994
#define PROC_SUPER_MAGIC	0x9fa0
#define DEVFS_SUPER_MAGIC	0x1373
#define EXT2_SUPER_MAGIC	0xef53
#define MSDOS_SUPER_MAGIC	0x4d44
#define PIPEFS_MAGIC		0x50495045
#define SOCKFS_MAGIC		0x534f434b
#define ANON_INODE_FS_MAGIC	0x09041934

#endif
