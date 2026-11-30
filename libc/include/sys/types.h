/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _SYS_TYPES_H
#define _SYS_TYPES_H

#include <stddef.h>
#include <abi/types.h>

typedef __k_pid_t	pid_t;
typedef __k_uid_t	uid_t;
typedef __k_gid_t	gid_t;
typedef __k_mode_t	mode_t;
typedef __k_dev_t	dev_t;
typedef __k_ino_t	ino_t;
typedef __k_nlink_t	nlink_t;
typedef __k_off_t	off_t;
typedef __k_time_t	time_t;
typedef __k_blksize_t	blksize_t;
typedef __k_blkcnt_t	blkcnt_t;
typedef __k_clockid_t	clockid_t;
typedef long		ssize_t;
typedef unsigned	useconds_t;
typedef long		suseconds_t;
typedef long		clock_t;
typedef unsigned	id_t;

#endif
