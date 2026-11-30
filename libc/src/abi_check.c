/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * libc declares its own POSIX structures rather than exposing the kernel's
 * __k_ names.  These assertions keep the two layouts in lock step.
 */
#include <stddef.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/utsname.h>
#include <termios.h>
#include <time.h>

#define SAME_SIZE(a, b) \
	_Static_assert(sizeof(struct a) == sizeof(struct b), #a " size")
#define SAME_FIELD(a, b, f) \
	_Static_assert(offsetof(struct a, f) == offsetof(struct b, f), \
	    #a "." #f " offset")

SAME_SIZE(timespec, __k_timespec);
SAME_FIELD(timespec, __k_timespec, tv_sec);
SAME_FIELD(timespec, __k_timespec, tv_nsec);

SAME_SIZE(stat, __k_stat);
SAME_FIELD(stat, __k_stat, st_dev);
SAME_FIELD(stat, __k_stat, st_ino);
SAME_FIELD(stat, __k_stat, st_mode);
SAME_FIELD(stat, __k_stat, st_nlink);
SAME_FIELD(stat, __k_stat, st_uid);
SAME_FIELD(stat, __k_stat, st_gid);
SAME_FIELD(stat, __k_stat, st_rdev);
SAME_FIELD(stat, __k_stat, st_size);
SAME_FIELD(stat, __k_stat, st_blksize);
SAME_FIELD(stat, __k_stat, st_blocks);
SAME_FIELD(stat, __k_stat, st_atim);
SAME_FIELD(stat, __k_stat, st_mtim);
SAME_FIELD(stat, __k_stat, st_ctim);

SAME_SIZE(termios, __k_termios);
SAME_FIELD(termios, __k_termios, c_lflag);
SAME_FIELD(termios, __k_termios, c_cc);
SAME_FIELD(termios, __k_termios, c_ispeed);

SAME_SIZE(winsize, __k_winsize);
SAME_SIZE(utsname, __k_utsname);
