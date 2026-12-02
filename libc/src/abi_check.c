/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * libc declares its own POSIX structures rather than exposing the kernel's
 * __k_ names.  These assertions keep the two layouts in lock step.
 */
#include <stddef.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/resource.h>
#include <sys/statfs.h>
#include <sys/statvfs.h>
#include <sys/time.h>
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

SAME_SIZE(flock, __k_flock);
SAME_FIELD(flock, __k_flock, l_start);
SAME_FIELD(flock, __k_flock, l_len);
SAME_FIELD(flock, __k_flock, l_pid);
SAME_SIZE(pollfd, __k_pollfd);
SAME_SIZE(timeval, __k_timeval);
SAME_SIZE(rlimit, __k_rlimit);
SAME_SIZE(rusage, __k_rusage);
SAME_FIELD(rusage, __k_rusage, ru_stime);
SAME_FIELD(rusage, __k_rusage, ru_nivcsw);

_Static_assert(sizeof(siginfo_t) == sizeof(struct __k_siginfo), "siginfo");
_Static_assert(offsetof(siginfo_t, si_addr) ==
    offsetof(struct __k_siginfo, si_addr), "siginfo.si_addr");
_Static_assert(offsetof(siginfo_t, si_status) ==
    offsetof(struct __k_siginfo, si_status), "siginfo.si_status");

SAME_SIZE(statvfs, __k_statvfs);
SAME_SIZE(statfs, __k_statfs);
SAME_SIZE(timeval, __k_timeval);
SAME_SIZE(itimerval, __k_itimerval);
SAME_FIELD(itimerval, __k_itimerval, it_value);
SAME_FIELD(statfs, __k_statfs, f_namelen);
SAME_FIELD(statvfs, __k_statvfs, f_files);
SAME_FIELD(statvfs, __k_statvfs, f_namemax);
