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

#endif
