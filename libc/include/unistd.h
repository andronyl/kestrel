/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _UNISTD_H
#define _UNISTD_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#include <stddef.h>
#include <sys/types.h>
#include <abi/fcntl.h>

#define _POSIX_VERSION		200809L
#define _POSIX2_VERSION		200809L
#define _POSIX_JOB_CONTROL	1
#define _POSIX_THREADS		200809L
#define _POSIX_THREAD_SAFE_FUNCTIONS 200809L
#define _POSIX_SEMAPHORES	200809L
#define _POSIX_SPIN_LOCKS	200809L
#define _POSIX_BARRIERS		200809L
#define _POSIX_READER_WRITER_LOCKS 200809L
#define _POSIX_TIMEOUTS		200809L
#define _POSIX_MAPPED_FILES	200809L
#define _POSIX_MEMORY_PROTECTION 200809L
#define _POSIX_SHARED_MEMORY_OBJECTS 200809L
#define _POSIX_THREAD_ATTR_STACKSIZE 200809L
#define _POSIX_THREAD_ATTR_STACKADDR 200809L
#define _POSIX_THREAD_PROCESS_SHARED 200809L
#define _POSIX_MONOTONIC_CLOCK	200809L
#define _POSIX_CLOCK_SELECTION	200809L
#define _POSIX_SPAWN		200809L
#define _POSIX_SAVED_IDS	1
#define _POSIX_NO_TRUNC		1
#define _POSIX_VDISABLE		'\0'

#define STDIN_FILENO	0
#define STDOUT_FILENO	1
#define STDERR_FILENO	2

/* sysconf() names, numbered as on Linux */
#define _SC_ARG_MAX		0
#define _SC_CHILD_MAX		1
#define _SC_CLK_TCK		2
#define _SC_NGROUPS_MAX		3
#define _SC_OPEN_MAX		4
#define _SC_STREAM_MAX		5
#define _SC_TZNAME_MAX		6
#define _SC_JOB_CONTROL		7
#define _SC_SAVED_IDS		8
#define _SC_TIMERS		11
#define _SC_FSYNC		15
#define _SC_MAPPED_FILES	16
#define _SC_MEMORY_PROTECTION	19
#define _SC_SEMAPHORES		21
#define _SC_SHARED_MEMORY_OBJECTS 22
#define _SC_VERSION		29
#define _SC_PAGESIZE		30
#define _SC_PAGE_SIZE		_SC_PAGESIZE
#define _SC_SEM_NSEMS_MAX	32
#define _SC_SEM_VALUE_MAX	33
#define _SC_LINE_MAX		43
#define _SC_RE_DUP_MAX		44
#define _SC_2_VERSION		46
#define _SC_IOV_MAX		60
#define _SC_THREADS		67
#define _SC_THREAD_SAFE_FUNCTIONS 68
#define _SC_GETGR_R_SIZE_MAX	69
#define _SC_GETPW_R_SIZE_MAX	70
#define _SC_LOGIN_NAME_MAX	71
#define _SC_TTY_NAME_MAX	72
#define _SC_THREAD_DESTRUCTOR_ITERATIONS 73
#define _SC_THREAD_KEYS_MAX	74
#define _SC_THREAD_STACK_MIN	75
#define _SC_THREAD_THREADS_MAX	76
#define _SC_THREAD_ATTR_STACKADDR 77
#define _SC_THREAD_ATTR_STACKSIZE 78
#define _SC_THREAD_PROCESS_SHARED 82
#define _SC_NPROCESSORS_CONF	83
#define _SC_NPROCESSORS_ONLN	84
#define _SC_PHYS_PAGES		85
#define _SC_AVPHYS_PAGES	86
#define _SC_ATEXIT_MAX		87
#define _SC_BARRIERS		133
#define _SC_CLOCK_SELECTION	137
#define _SC_MONOTONIC_CLOCK	149
#define _SC_READER_WRITER_LOCKS	153
#define _SC_SPIN_LOCKS		154
#define _SC_SPAWN		159
#define _SC_TIMEOUTS		164
#define _SC_SYMLOOP_MAX		173
#define _SC_HOST_NAME_MAX	180

/* pathconf() names */
#define _PC_LINK_MAX		0
#define _PC_MAX_CANON		1
#define _PC_MAX_INPUT		2
#define _PC_NAME_MAX		3
#define _PC_PATH_MAX		4
#define _PC_PIPE_BUF		5

extern char **environ;
extern char *optarg;
extern int optind, opterr, optopt;

ssize_t read(int fd, void *buf, size_t n);
ssize_t write(int fd, const void *buf, size_t n);
ssize_t pread(int fd, void *buf, size_t n, off_t off);
ssize_t pwrite(int fd, const void *buf, size_t n, off_t off);
int close(int fd);
off_t lseek(int fd, off_t off, int whence);
int dup(int fd);
int dup2(int oldfd, int newfd);
int pipe(int fds[2]);
int ftruncate(int fd, off_t len);
int truncate(const char *path, off_t len);
int fsync(int fd);
void sync(void);
int isatty(int fd);
char *ttyname(int fd);
int ttyname_r(int fd, char *buf, size_t size);

pid_t fork(void);
int execve(const char *path, char *const argv[], char *const envp[]);
int execv(const char *path, char *const argv[]);
int execvp(const char *file, char *const argv[]);
int execvpe(const char *file, char *const argv[], char *const envp[]);
int execl(const char *path, const char *arg, ...);
int execlp(const char *file, const char *arg, ...);
int execle(const char *path, const char *arg, ...);
_Noreturn void _exit(int status);

pid_t getpid(void);
pid_t gettid(void);
int getpagesize(void);
int pipe2(int fds[2], int flags);
int dup3(int oldfd, int newfd, int flags);
int fdatasync(int fd);
int issetugid(void);
int getresuid(uid_t *r, uid_t *e, uid_t *s);
int getresgid(gid_t *r, gid_t *e, gid_t *s);
int getentropy(void *buf, size_t len);
pid_t getppid(void);
pid_t getpgrp(void);
pid_t setpgrp(void);
pid_t getpgid(pid_t pid);
int setpgid(pid_t pid, pid_t pgid);
pid_t setsid(void);
pid_t getsid(pid_t pid);
pid_t tcgetpgrp(int fd);
int tcsetpgrp(int fd, pid_t pgrp);
uid_t getuid(void);
uid_t geteuid(void);
gid_t getgid(void);
gid_t getegid(void);
int setuid(uid_t uid);
int setgid(gid_t gid);
int seteuid(uid_t uid);
int setegid(gid_t gid);
int setreuid(uid_t ruid, uid_t euid);
int setregid(gid_t rgid, gid_t egid);
int nice(int incr);
int lockf(int fd, int cmd, off_t len);

#define F_ULOCK	0
#define F_LOCK	1
#define F_TLOCK	2
#define F_TEST	3
int getgroups(int size, gid_t list[]);
char *getlogin(void);
int getlogin_r(char *name, size_t size);

int chdir(const char *path);
int fchdir(int fd);
char *getcwd(char *buf, size_t size);
int access(const char *path, int mode);
int link(const char *oldpath, const char *newpath);
int symlink(const char *target, const char *path);
ssize_t readlink(const char *restrict path, char *restrict buf, size_t size);
int unlink(const char *path);
int rmdir(const char *path);
int chown(const char *path, uid_t uid, gid_t gid);
int faccessat(int dirfd, const char *path, int mode, int flag);
int unlinkat(int dirfd, const char *path, int flag);
int linkat(int olddirfd, const char *oldpath, int newdirfd,
    const char *newpath, int flag);
int symlinkat(const char *target, int dirfd, const char *path);
ssize_t readlinkat(int dirfd, const char *restrict path, char *restrict buf,
    size_t size);
int fchownat(int dirfd, const char *path, uid_t uid, gid_t gid, int flag);
int lchown(const char *path, uid_t uid, gid_t gid);
int fchown(int fd, uid_t uid, gid_t gid);

unsigned sleep(unsigned seconds);
int usleep(useconds_t usec);
unsigned alarm(unsigned seconds);
int pause(void);

void *sbrk(__INTPTR_TYPE__ increment);
int brk(void *addr);
long sysconf(int name);
long pathconf(const char *path, int name);
long fpathconf(int fd, int name);
int gethostname(char *name, size_t len);

int getopt(int argc, char *const argv[], const char *optstring);

int daemon(int nochdir, int noclose);

char *getwd(char *buf);

__END_DECLS

#endif
