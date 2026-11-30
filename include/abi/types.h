/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * Primitive types shared by the kernel and libc.  Everything that crosses
 * the system call boundary must be defined in terms of these so that the
 * two sides can never disagree about sizes.
 */
#ifndef _ABI_TYPES_H
#define _ABI_TYPES_H

typedef __INT32_TYPE__		__k_int32;
typedef __UINT16_TYPE__		__k_uint16;
typedef __UINT32_TYPE__		__k_uint32;
typedef __INT64_TYPE__		__k_int64;
typedef __UINT64_TYPE__		__k_uint64;

typedef __k_int32		__k_pid_t;
typedef __k_uint32		__k_uid_t;
typedef __k_uint32		__k_gid_t;
typedef __k_uint32		__k_mode_t;
typedef __k_uint32		__k_dev_t;
typedef __k_uint32		__k_ino_t;
typedef __k_uint32		__k_nlink_t;
typedef __k_int64		__k_off_t;
typedef __k_int64		__k_time_t;
typedef __k_int32		__k_blksize_t;
typedef __k_int64		__k_blkcnt_t;
typedef __k_uint32		__k_sigset_t;
typedef __k_int32		__k_clockid_t;

#endif
