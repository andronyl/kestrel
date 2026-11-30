/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _ABI_STAT_H
#define _ABI_STAT_H

#include <abi/types.h>
#include <abi/time.h>

#define S_IFMT		0170000
#define S_IFSOCK	0140000
#define S_IFLNK		0120000
#define S_IFREG		0100000
#define S_IFBLK		0060000
#define S_IFDIR		0040000
#define S_IFCHR		0020000
#define S_IFIFO		0010000

#define S_ISUID		04000
#define S_ISGID		02000
#define S_ISVTX		01000
#define S_IRWXU		00700
#define S_IRUSR		00400
#define S_IWUSR		00200
#define S_IXUSR		00100
#define S_IRWXG		00070
#define S_IRGRP		00040
#define S_IWGRP		00020
#define S_IXGRP		00010
#define S_IRWXO		00007
#define S_IROTH		00004
#define S_IWOTH		00002
#define S_IXOTH		00001

#define S_ISREG(m)	(((m) & S_IFMT) == S_IFREG)
#define S_ISDIR(m)	(((m) & S_IFMT) == S_IFDIR)
#define S_ISCHR(m)	(((m) & S_IFMT) == S_IFCHR)
#define S_ISBLK(m)	(((m) & S_IFMT) == S_IFBLK)
#define S_ISFIFO(m)	(((m) & S_IFMT) == S_IFIFO)
#define S_ISLNK(m)	(((m) & S_IFMT) == S_IFLNK)
#define S_ISSOCK(m)	(((m) & S_IFMT) == S_IFSOCK)

struct __k_stat {
	__k_dev_t	st_dev;
	__k_ino_t	st_ino;
	__k_mode_t	st_mode;
	__k_nlink_t	st_nlink;
	__k_uid_t	st_uid;
	__k_gid_t	st_gid;
	__k_dev_t	st_rdev;
	__k_uint32	__pad;
	__k_off_t	st_size;
	__k_blksize_t	st_blksize;
	__k_uint32	__pad2;
	__k_blkcnt_t	st_blocks;
	struct __k_timespec st_atim;
	struct __k_timespec st_mtim;
	struct __k_timespec st_ctim;
};

#endif
