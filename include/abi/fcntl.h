/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _ABI_FCNTL_H
#define _ABI_FCNTL_H

#include <abi/types.h>

#define O_RDONLY	0x0000
#define O_WRONLY	0x0001
#define O_RDWR		0x0002
#define O_ACCMODE	0x0003
#define O_CREAT		0x0040
#define O_EXCL		0x0080
#define O_NOCTTY	0x0100
#define O_TRUNC		0x0200
#define O_APPEND	0x0400
#define O_NONBLOCK	0x0800
#define O_DIRECTORY	0x10000
#define O_NOFOLLOW	0x20000
/* Accepted and meaningless: tmpfs writes are never delayed. */
#define O_DSYNC		0x1000
#define O_SYNC		0x101000
#define O_RSYNC		O_SYNC
#define O_CLOEXEC	0x80000

#define F_DUPFD		0
#define F_GETFD		1
#define F_SETFD		2
#define F_GETFL		3
#define F_SETFL		4
#define F_GETLK		5
#define F_SETLK		6
#define F_SETLKW	7
#define F_DUPFD_CLOEXEC	1030

/* Advisory record locks */
#define F_RDLCK		0
#define F_WRLCK		1
#define F_UNLCK		2

#define FD_CLOEXEC	1

#define AT_FDCWD		(-100)
#define AT_SYMLINK_NOFOLLOW	0x100
#define AT_REMOVEDIR		0x200	/* unlinkat() */
#define AT_EACCESS		0x200	/* faccessat() */
#define AT_SYMLINK_FOLLOW	0x400

#define SEEK_SET	0
#define SEEK_CUR	1
#define SEEK_END	2

#define F_OK		0
#define X_OK		1
#define W_OK		2
#define R_OK		4

struct __k_flock {
	short		l_type;
	short		l_whence;
	__k_off_t	l_start;
	__k_off_t	l_len;		/* 0: to the end of the file, and beyond */
	__k_pid_t	l_pid;
};

#endif
