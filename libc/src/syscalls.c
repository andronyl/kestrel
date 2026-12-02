/* SPDX-License-Identifier: BSD-2-Clause */
/* Thin wrappers around system calls. */
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <sys/inotify.h>
#include <sys/statfs.h>
#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <sched.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/times.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <utime.h>

#include "internal.h"


ssize_t read(int fd, void *buf, size_t n) { return __SC3(read, fd, buf, n); }
ssize_t write(int fd, const void *buf, size_t n)
{
	return __SC3(write, fd, buf, n);
}

ssize_t pread(int fd, void *buf, size_t n, off_t off)
{
	return __syscall_ret(__syscall5(SYS_pread, fd, (long)buf, (long)n,
	    (long)(uint32_t)off, (long)((uint64_t)off >> 32)));
}

ssize_t pwrite(int fd, const void *buf, size_t n, off_t off)
{
	return __syscall_ret(__syscall5(SYS_pwrite, fd, (long)buf, (long)n,
	    (long)(uint32_t)off, (long)((uint64_t)off >> 32)));
}
int close(int fd) { return __SC1(close, fd); }
int dup(int fd) { return __SC1(dup, fd); }
int dup2(int oldfd, int newfd) { return __SC2(dup2, oldfd, newfd); }
int pipe(int fds[2]) { return __SC1(pipe, fds); }

int open(const char *path, int flags, ...)
{
	mode_t mode = 0;

	if (flags & O_CREAT) {
		va_list ap;
		va_start(ap, flags);
		mode = va_arg(ap, mode_t);
		va_end(ap);
	}
	return __SC3(open, path, flags, mode);
}

int creat(const char *path, mode_t mode)
{
	return open(path, O_WRONLY | O_CREAT | O_TRUNC, mode);
}

int fcntl(int fd, int cmd, ...)
{
	va_list ap;
	long arg;

	va_start(ap, cmd);
	arg = va_arg(ap, long);	/* an int or a pointer: both fit */
	va_end(ap);
	return __SC3(fcntl, fd, cmd, arg);
}

int ioctl(int fd, unsigned long req, ...)
{
	va_list ap;
	void *arg;

	va_start(ap, req);
	arg = va_arg(ap, void *);
	va_end(ap);
	return __SC3(ioctl, fd, req, arg);
}

off_t lseek(int fd, off_t off, int whence)
{
	if (__SC3(lseek, fd, &off, whence) < 0)
		return -1;
	return off;
}

int ftruncate(int fd, off_t len)
{
	return __SC3(ftruncate, fd, (uint32_t)len, (uint32_t)(len >> 32));
}

int truncate(const char *path, off_t len)
{
	return __SC3(truncate, path, (uint32_t)len, (uint32_t)(len >> 32));
}

/* All file systems live in memory: there is never anything to write back. */
int fsync(int fd)
{
	struct stat st;
	return fstat(fd, &st);
}

void sync(void)
{
}

int execve(const char *path, char *const argv[], char *const envp[])
{
	return __SC3(execve, path, argv, envp);
}

_Noreturn void _exit(int status)
{
	__syscall1(SYS_exit, status);
	__builtin_unreachable();
}

_Noreturn void _Exit(int status)
{
	_exit(status);
}

pid_t wait(int *status) { return waitpid(-1, status, 0); }
pid_t waitpid(pid_t pid, int *status, int options)
{
	return __SC3(waitpid, pid, status, options);
}

pid_t getpid(void) { return __syscall0(SYS_getpid); }
pid_t getppid(void) { return __syscall0(SYS_getppid); }
pid_t getpgrp(void) { return __syscall1(SYS_getpgid, 0); }
pid_t getpgid(pid_t pid) { return __SC1(getpgid, pid); }
int setpgid(pid_t pid, pid_t pgid) { return __SC2(setpgid, pid, pgid); }
pid_t setsid(void) { return __SC0(setsid); }
pid_t getsid(pid_t pid) { return __SC1(getsid, pid); }
uid_t getuid(void) { return __syscall0(SYS_getuid); }
uid_t geteuid(void) { return __syscall0(SYS_geteuid); }
gid_t getgid(void) { return __syscall0(SYS_getgid); }
gid_t getegid(void) { return __syscall0(SYS_getegid); }
int setuid(uid_t uid) { return __SC1(setuid, uid); }
int setgid(gid_t gid) { return __SC1(setgid, gid); }

/*
 * Processes have no supplementary groups (NGROUPS_MAX is 0): the list is
 * always empty, and the only list that can be set is the empty one.
 */
int getgroups(int size, gid_t list[])
{
	(void)size, (void)list;
	return 0;
}

int setgroups(size_t size, const gid_t *list)
{
	(void)list;
	if (geteuid() != 0) {
		errno = EPERM;
		return -1;
	}
	if (size > 0) {
		errno = EINVAL;
		return -1;
	}
	return 0;
}

int initgroups(const char *user, gid_t group)
{
	(void)user, (void)group;
	return setgroups(0, NULL);
}

int chdir(const char *path) { return __SC1(chdir, path); }
int fchdir(int fd) { return __SC1(fchdir, fd); }

char *getcwd(char *buf, size_t size)
{
	if (__SC2(getcwd, buf, size) < 0)
		return NULL;
	return buf;
}

int access(const char *path, int mode) { return __SC2(access, path, mode); }
int link(const char *a, const char *b) { return __SC2(link, a, b); }
int symlink(const char *a, const char *b) { return __SC2(symlink, a, b); }
ssize_t readlink(const char *restrict path, char *restrict buf, size_t size)
{
	return __SC3(readlink, path, buf, size);
}
int unlink(const char *path) { return __SC1(unlink, path); }
int rmdir(const char *path) { return __SC1(rmdir, path); }
int rename(const char *a, const char *b) { return __SC2(rename, a, b); }
int chown(const char *path, uid_t uid, gid_t gid)
{
	return __SC4(chown, path, uid, gid, 1);
}
int lchown(const char *path, uid_t uid, gid_t gid)
{
	return __SC4(chown, path, uid, gid, 0);
}
int fchown(int fd, uid_t uid, gid_t gid)
{
	return __SC3(fchown, fd, uid, gid);
}

int stat(const char *restrict path, struct stat *restrict st)
{
	return __SC2(stat, path, st);
}
int lstat(const char *restrict path, struct stat *restrict st)
{
	return __SC2(lstat, path, st);
}
int fstat(int fd, struct stat *st) { return __SC2(fstat, fd, st); }
int mkdir(const char *path, mode_t mode) { return __SC2(mkdir, path, mode); }
int mknod(const char *path, mode_t mode, dev_t dev)
{
	return __SC3(mknod, path, mode, dev);
}
int mkfifo(const char *path, mode_t mode)
{
	return mknod(path, S_IFIFO | (mode & 07777), 0);
}
int chmod(const char *path, mode_t mode) { return __SC2(chmod, path, mode); }
int fchmod(int fd, mode_t mode) { return __SC2(fchmod, fd, mode); }
mode_t umask(mode_t mask) { return __syscall1(SYS_umask, mask); }

int utimensat(int dirfd, const char *path, const struct timespec times[2],
    int flags)
{
	if (!path) {
		errno = EFAULT;
		return -1;
	}
	return __SC4(utimensat, dirfd, path, times, flags);
}

int futimens(int fd, const struct timespec times[2])
{
	return __SC4(utimensat, fd, NULL, times, 0);
}

int openat(int dirfd, const char *path, int flags, ...)
{
	mode_t mode = 0;

	if (flags & O_CREAT) {
		va_list ap;
		va_start(ap, flags);
		mode = va_arg(ap, mode_t);
		va_end(ap);
	}
	return __SC4(openat, dirfd, path, flags, mode);
}

int fstatat(int dirfd, const char *restrict path, struct stat *restrict st,
    int flag)
{
	return __SC4(fstatat, dirfd, path, st, flag);
}

int faccessat(int dirfd, const char *path, int mode, int flag)
{
	return __SC4(faccessat, dirfd, path, mode, flag);
}

int mkdirat(int dirfd, const char *path, mode_t mode)
{
	return __SC3(mkdirat, dirfd, path, mode);
}

int mknodat(int dirfd, const char *path, mode_t mode, dev_t dev)
{
	return __SC4(mknodat, dirfd, path, mode, dev);
}

int mkfifoat(int dirfd, const char *path, mode_t mode)
{
	return mknodat(dirfd, path, S_IFIFO | (mode & 07777), 0);
}

int unlinkat(int dirfd, const char *path, int flag)
{
	return __SC3(unlinkat, dirfd, path, flag);
}

int renameat(int olddirfd, const char *oldpath, int newdirfd,
    const char *newpath)
{
	return __SC4(renameat, olddirfd, oldpath, newdirfd, newpath);
}

int linkat(int olddirfd, const char *oldpath, int newdirfd,
    const char *newpath, int flag)
{
	return __syscall_ret(__syscall5(SYS_linkat, olddirfd, (long)oldpath,
	    newdirfd, (long)newpath, flag));
}

int symlinkat(const char *target, int dirfd, const char *path)
{
	return __SC3(symlinkat, target, dirfd, path);
}

ssize_t readlinkat(int dirfd, const char *restrict path, char *restrict buf,
    size_t size)
{
	return __SC4(readlinkat, dirfd, path, buf, size);
}

int fchmodat(int dirfd, const char *path, mode_t mode, int flag)
{
	return __SC4(fchmodat, dirfd, path, mode, flag);
}

int fchownat(int dirfd, const char *path, uid_t uid, gid_t gid, int flag)
{
	return __syscall_ret(__syscall5(SYS_fchownat, dirfd, (long)path, uid,
	    gid, flag));
}

int utime(const char *path, const struct utimbuf *times)
{
	struct timespec ts[2];

	if (!times)
		return utimensat(AT_FDCWD, path, NULL, 0);
	ts[0] = (struct timespec){ .tv_sec = times->actime };
	ts[1] = (struct timespec){ .tv_sec = times->modtime };
	return utimensat(AT_FDCWD, path, ts, 0);
}

int kill(pid_t pid, int sig) { return __SC2(kill, pid, sig); }

int killpg(pid_t pgrp, int sig)
{
	if (pgrp <= 1) {
		errno = EINVAL;
		return -1;
	}
	return kill(-pgrp, sig);
}

/* POSIX: raise() signals the calling thread. */
int raise(int sig)
{
	return __syscall_ret(__syscall3(SYS_tgkill, getpid(),
	    __syscall0(SYS_gettid), sig));
}

pid_t gettid(void) { return __syscall0(SYS_gettid); }

unsigned alarm(unsigned seconds) { return __syscall1(SYS_alarm, seconds); }
int pause(void) { return __SC0(pause); }

int clock_gettime(clockid_t clk, struct timespec *ts)
{
	return __SC2(clock_gettime, clk, ts);
}

int nanosleep(const struct timespec *req, struct timespec *rem)
{
	return __SC2(nanosleep, req, rem);
}

clock_t times(struct tms *buf)
{
	struct __k_tms k;
	long r = __SC1(times, &k);

	if (r < 0)
		return -1;
	buf->tms_utime = k.tms_utime;
	buf->tms_stime = k.tms_stime;
	buf->tms_cutime = k.tms_cutime;
	buf->tms_cstime = k.tms_cstime;
	return r;
}

int uname(struct utsname *buf) { return __SC1(uname, buf); }

int gethostname(char *name, size_t len)
{
	struct utsname u;
	size_t n;

	if (uname(&u) < 0)
		return -1;
	n = 0;
	while (u.nodename[n])
		n++;
	if (n + 1 > len) {
		errno = ENAMETOOLONG;
		return -1;
	}
	for (size_t i = 0; i <= n; i++)
		name[i] = u.nodename[i];
	return 0;
}

int gettimeofday(struct timeval *restrict tv, void *restrict tz)
{
	struct timespec ts;

	if (clock_gettime(CLOCK_REALTIME, &ts) < 0)
		return -1;
	tv->tv_sec = ts.tv_sec;
	tv->tv_usec = ts.tv_nsec / 1000;
	tv->__reserved = 0;
	if (tz) {
		struct timezone *z = tz;
		z->tz_minuteswest = 0;
		z->tz_dsttime = 0;
	}
	return 0;
}

static uintptr_t cur_brk;

int brk(void *addr)
{
	uintptr_t r = __syscall1(SYS_brk, (long)addr);

	cur_brk = r;
	if (r < (uintptr_t)addr) {
		errno = ENOMEM;
		return -1;
	}
	return 0;
}

void *sbrk(intptr_t increment)
{
	uintptr_t old;

	if (!cur_brk)
		cur_brk = __syscall1(SYS_brk, 0);
	old = cur_brk;
	if (increment == 0)
		return (void *)old;
	if ((increment > 0 && old + increment < old) ||
	    (increment < 0 && old < (uintptr_t)-increment) ||
	    brk((void *)(old + increment)) < 0) {
		errno = ENOMEM;
		return (void *)-1;
	}
	return (void *)old;
}

/* Memory, in pages, from the kernel's statistics in /proc/meminfo. */
static long meminfo_pages(const char *field)
{
	char buf[512], *p;
	int fd = open("/proc/meminfo", O_RDONLY | O_CLOEXEC);
	ssize_t n;

	if (fd < 0)
		return -1;
	n = read(fd, buf, sizeof(buf) - 1);
	close(fd);
	if (n <= 0)
		return -1;
	buf[n] = '\0';
	if (!(p = strstr(buf, field)))
		return -1;
	return strtol(p + strlen(field), NULL, 10) / 4;	/* kB to pages */
}

/*
 * The options this system supports report their version (or 1); the
 * limits are those in <limits.h> and <pthread.h>.  Unknown names, and
 * options it does not support, give -1 (only the former set errno).
 */
long sysconf(int name)
{
	switch (name) {
	case _SC_ARG_MAX:	return 131072;
	case _SC_CHILD_MAX:	return CHILD_MAX;
	case _SC_CLK_TCK:	return __K_CLK_TCK;
	case _SC_NGROUPS_MAX:	return NGROUPS_MAX;
	case _SC_OPEN_MAX:	return OPEN_MAX;
	case _SC_STREAM_MAX:	return OPEN_MAX;
	case _SC_TZNAME_MAX:	return 6;
	case _SC_PAGESIZE:	return 4096;
	case _SC_LINE_MAX:	return 2048;
	case _SC_RE_DUP_MAX:	return 255;
	case _SC_IOV_MAX:	return IOV_MAX;
	case _SC_SEM_NSEMS_MAX:	return -1;	/* no fixed limit */
	case _SC_SEM_VALUE_MAX:	return INT_MAX;
	case _SC_GETGR_R_SIZE_MAX:
	case _SC_GETPW_R_SIZE_MAX:
		return 1024;
	case _SC_LOGIN_NAME_MAX: return LOGIN_NAME_MAX;
	case _SC_TTY_NAME_MAX:	return TTY_NAME_MAX;
	case _SC_HOST_NAME_MAX:	return HOST_NAME_MAX;
	case _SC_SYMLOOP_MAX:	return SYMLOOP_MAX;
	case _SC_ATEXIT_MAX:	return 32;
	case _SC_THREAD_DESTRUCTOR_ITERATIONS: return 4;
	case _SC_THREAD_KEYS_MAX: return PTHREAD_KEYS_MAX;
	case _SC_THREAD_STACK_MIN: return PTHREAD_STACK_MIN;
	case _SC_THREAD_THREADS_MAX: return -1;
	case _SC_NPROCESSORS_CONF:
	case _SC_NPROCESSORS_ONLN:
		return 1;
	case _SC_PHYS_PAGES:	return meminfo_pages("MemTotal:");
	case _SC_AVPHYS_PAGES:	return meminfo_pages("MemFree:");

	case _SC_JOB_CONTROL:
	case _SC_SAVED_IDS:
		return 1;
	case _SC_TIMERS:	return -1;
	case _SC_FSYNC:
	case _SC_MAPPED_FILES:
	case _SC_MEMORY_PROTECTION:
	case _SC_SEMAPHORES:
	case _SC_SHARED_MEMORY_OBJECTS:
	case _SC_VERSION:
	case _SC_2_VERSION:
	case _SC_THREADS:
	case _SC_THREAD_SAFE_FUNCTIONS:
	case _SC_THREAD_ATTR_STACKADDR:
	case _SC_THREAD_ATTR_STACKSIZE:
	case _SC_THREAD_PROCESS_SHARED:
	case _SC_BARRIERS:
	case _SC_CLOCK_SELECTION:
	case _SC_MONOTONIC_CLOCK:
	case _SC_READER_WRITER_LOCKS:
	case _SC_SPIN_LOCKS:
	case _SC_SPAWN:
	case _SC_TIMEOUTS:
		return 200809L;
	default:
		errno = EINVAL;
		return -1;
	}
}

long fpathconf(int fd, int name)
{
	(void)fd;
	switch (name) {
	case _PC_LINK_MAX:	return 65535;
	case _PC_MAX_CANON:	return 512;
	case _PC_MAX_INPUT:	return 1024;
	case _PC_NAME_MAX:	return 255;
	case _PC_PATH_MAX:	return 4096;
	case _PC_PIPE_BUF:	return 4096;
	default:
		errno = EINVAL;
		return -1;
	}
}

long pathconf(const char *path, int name)
{
	struct stat st;

	if (stat(path, &st) < 0)
		return -1;
	return fpathconf(-1, name);
}

int sched_yield(void) { return __SC0(sched_yield); }
int sched_get_priority_max(int policy) { (void)policy; return 0; }
int sched_get_priority_min(int policy) { (void)policy; return 0; }

int getpagesize(void) { return 4096; }

/* The System V spelling of setpgid(0, 0). */
pid_t setpgrp(void) { return setpgid(0, 0); }

int pipe2(int fds[2], int flags) { return __SC2(pipe2, fds, flags); }
int dup3(int oldfd, int newfd, int flags)
{
	return __SC3(dup3, oldfd, newfd, flags);
}

int fdatasync(int fd) { return fsync(fd); }

/* Kestrel has no set-user-ID programs worth the name, but answer anyway. */
int issetugid(void)
{
	return getuid() != geteuid() || getgid() != getegid();
}

int getresuid(uid_t *r, uid_t *e, uid_t *s)
{
	/* The saved ID is not visible to user space; it starts as euid. */
	*r = getuid();
	*e = *s = geteuid();
	return 0;
}

int getresgid(gid_t *r, gid_t *e, gid_t *s)
{
	*r = getgid();
	*e = *s = getegid();
	return 0;
}

int posix_fallocate(int fd, off_t off, off_t len)
{
	struct stat st;

	if (off < 0 || len <= 0)
		return EINVAL;
	if (fstat(fd, &st) < 0)
		return errno;
	if (st.st_size < off + len && ftruncate(fd, off + len) < 0)
		return errno;
	return 0;
}

int clock_nanosleep(clockid_t clk, int flags, const struct timespec *req,
    struct timespec *rem)
{
	struct timespec rel = *req;

	if (flags & TIMER_ABSTIME) {
		struct timespec now;
		if (clock_gettime(clk, &now) < 0)
			return errno;
		rel.tv_sec = req->tv_sec - now.tv_sec;
		rel.tv_nsec = req->tv_nsec - now.tv_nsec;
		if (rel.tv_nsec < 0) {
			rel.tv_nsec += 1000000000;
			rel.tv_sec--;
		}
		if (rel.tv_sec < 0)
			return 0;
		rem = NULL;
	}
	return nanosleep(&rel, rem) < 0 ? errno : 0;
}

/* Detach from the terminal and run in the background (BSD). */
int daemon(int nochdir, int noclose)
{
	switch (fork()) {
	case -1:
		return -1;
	case 0:
		break;
	default:
		_exit(0);
	}
	if (setsid() < 0)
		return -1;
	if (!nochdir)
		chdir("/");
	if (!noclose) {
		int fd = open("/dev/null", O_RDWR);
		if (fd < 0)
			return -1;
		dup2(fd, 0);
		dup2(fd, 1);
		dup2(fd, 2);
		if (fd > 2)
			close(fd);
	}
	return 0;
}

/* inotify (Linux): file system events. */
int inotify_init1(int flags)
{
	return __SC1(inotify_init1, flags);
}

int inotify_init(void)
{
	return inotify_init1(0);
}

int inotify_add_watch(int fd, const char *path, uint32_t mask)
{
	return __SC3(inotify_add_watch, fd, path, mask);
}

int inotify_rm_watch(int fd, int wd)
{
	return __SC2(inotify_rm_watch, fd, wd);
}

int statfs(const char *path, struct statfs *buf)
{
	return __SC2(statfs, path, buf);
}

int fstatfs(int fd, struct statfs *buf)
{
	return __SC2(fstatfs, fd, buf);
}

/* The old form of getcwd, for a buffer of PATH_MAX bytes. */
char *getwd(char *buf)
{
	return getcwd(buf, PATH_MAX);
}

int getitimer(int which, struct itimerval *value)
{
	return __SC2(getitimer, which, value);
}

int setitimer(int which, const struct itimerval *restrict value,
    struct itimerval *restrict old)
{
	return __SC3(setitimer, which, value, old);
}

int sigtimedwait(const sigset_t *restrict set, siginfo_t *restrict info,
    const struct timespec *restrict timeout)
{
	return __SC3(sigtimedwait, set, info, timeout);
}

int sigwaitinfo(const sigset_t *restrict set, siginfo_t *restrict info)
{
	return sigtimedwait(set, info, NULL);
}

/* Unlike the others, sigwait returns its error rather than setting errno. */
int sigwait(const sigset_t *restrict set, int *restrict sig)
{
	int r;

	do
		r = sigtimedwait(set, NULL, NULL);
	while (r < 0 && errno == EINTR);
	if (r < 0)
		return errno;
	*sig = r;
	return 0;
}
