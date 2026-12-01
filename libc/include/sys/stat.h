/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _SYS_STAT_H
#define _SYS_STAT_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#include <sys/types.h>
#include <time.h>
#include <abi/stat.h>

/* Layout matches struct __k_stat; see src/abi_check.c. */
struct stat {
	dev_t		st_dev;
	ino_t		st_ino;
	mode_t		st_mode;
	nlink_t		st_nlink;
	uid_t		st_uid;
	gid_t		st_gid;
	dev_t		st_rdev;
	unsigned	__pad;
	off_t		st_size;
	blksize_t	st_blksize;
	unsigned	__pad2;
	blkcnt_t	st_blocks;
	struct timespec	st_atim;
	struct timespec	st_mtim;
	struct timespec	st_ctim;
};

#define st_atime	st_atim.tv_sec
#define st_mtime	st_mtim.tv_sec
#define st_ctime	st_ctim.tv_sec

int stat(const char *restrict path, struct stat *restrict st);
int lstat(const char *restrict path, struct stat *restrict st);
int fstat(int fd, struct stat *st);
int mkdir(const char *path, mode_t mode);
int mkfifo(const char *path, mode_t mode);
int mknod(const char *path, mode_t mode, dev_t dev);
int chmod(const char *path, mode_t mode);
int fchmod(int fd, mode_t mode);
mode_t umask(mode_t mask);
int utimensat(int dirfd, const char *path, const struct timespec times[2],
    int flags);
int futimens(int fd, const struct timespec times[2]);
int fstatat(int dirfd, const char *restrict path, struct stat *restrict st,
    int flag);
int mkdirat(int dirfd, const char *path, mode_t mode);
int mknodat(int dirfd, const char *path, mode_t mode, dev_t dev);
int mkfifoat(int dirfd, const char *path, mode_t mode);
int fchmodat(int dirfd, const char *path, mode_t mode, int flag);

__END_DECLS

#endif
