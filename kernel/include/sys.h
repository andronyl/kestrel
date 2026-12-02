/* SPDX-License-Identifier: BSD-2-Clause */
/* System call handlers.  Each returns a result or a negated errno. */
#ifndef _SYS_H
#define _SYS_H

#include <kernel.h>

#include <abi/poll.h>
#include <abi/resource.h>
#include <abi/signal.h>
#include <abi/stat.h>
#include <abi/time.h>
#include <abi/utsname.h>

/* sys_proc.c */
long sys_exit(int status);
long sys_fork(void);
long sys_execve(const char *path, char *const *argv, char *const *envp);
long sys_waitpid(pid_t pid, int *status, int options);
long sys_getpid(void);
long sys_getppid(void);
long sys_brk(uintptr_t addr);
long sys_getuid(void);
long sys_geteuid(void);
long sys_getgid(void);
long sys_getegid(void);
long sys_setuid(uid_t uid);
long sys_setgid(gid_t gid);
long sys_setpgid(pid_t pid, pid_t pgid);
long sys_getpgid(pid_t pid);
long sys_setsid(void);
long sys_getsid(pid_t pid);
long sys_sched_yield(void);
long sys_times(struct __k_tms *buf);
long sys_uname(struct __k_utsname *buf);

/* sys_signal.c and proc/signal.c */
long sys_kill(pid_t pid, int sig);
long sys_sigaction(int sig, const struct __k_sigaction *act,
    struct __k_sigaction *oact);
long sys_sigprocmask(int how, const sigset_t *set, sigset_t *oset);
long sys_sigpending(sigset_t *set);
long sys_sigsuspend(const sigset_t *mask);
long sys_sigreturn(void);
long sys_pause(void);
long sys_alarm(unsigned seconds);

/* sys_time.c */
long sys_nanosleep(const struct __k_timespec *req, struct __k_timespec *rem);
long sys_clock_gettime(int clk, struct __k_timespec *ts);
void clock_realtime(struct __k_timespec *ts);
void rtc_init(void);

/* sys_fs.c */
long sys_read(int fd, void *buf, size_t n);
long sys_write(int fd, const void *buf, size_t n);
long sys_open(const char *path, int flags, mode_t mode);
long sys_close(int fd);
long sys_lseek(int fd, off_t *offset, int whence);
long sys_dup(int fd);
long sys_dup2(int oldfd, int newfd);
long sys_pipe(int *fds);
long sys_fcntl(int fd, int cmd, uintptr_t arg);
long sys_ioctl(int fd, unsigned long req, void *arg);
long sys_stat(const char *path, struct __k_stat *st);
long sys_lstat(const char *path, struct __k_stat *st);
long sys_fstat(int fd, struct __k_stat *st);
long sys_mkdir(const char *path, mode_t mode);
long sys_mknod(const char *path, mode_t mode, dev_t dev);
long sys_rmdir(const char *path);
long sys_unlink(const char *path);
long sys_link(const char *oldpath, const char *newpath);
long sys_symlink(const char *target, const char *path);
long sys_readlink(const char *path, char *buf, size_t size);
long sys_rename(const char *oldpath, const char *newpath);
long sys_getdents(int fd, void *buf, size_t n);
long sys_chdir(const char *path);
long sys_fchdir(int fd);
long sys_getcwd(char *buf, size_t size);
long sys_umask(mode_t mask);
long sys_access(const char *path, int mode);
long sys_truncate(const char *path, uint32_t lo, uint32_t hi);
long sys_ftruncate(int fd, uint32_t lo, uint32_t hi);
long sys_chmod(const char *path, mode_t mode);
long sys_fchmod(int fd, mode_t mode);
long sys_chown(const char *path, uid_t uid, gid_t gid, int follow);
long sys_fchown(int fd, uid_t uid, gid_t gid);
long sys_utimens(const char *path, const struct __k_timespec *times);

struct __k_statvfs;
struct __k_statfs;
long sys_statvfs(const char *path, struct __k_statvfs *st);
long sys_fstatvfs(int fd, struct __k_statvfs *st);

long sys_openat(int dirfd, const char *path, int flags, mode_t mode);
long sys_fstatat(int dirfd, const char *path, struct __k_stat *st, int flag);
long sys_faccessat(int dirfd, const char *path, int mode, int flag);
long sys_mkdirat(int dirfd, const char *path, mode_t mode);
long sys_mknodat(int dirfd, const char *path, mode_t mode, dev_t dev);
long sys_unlinkat(int dirfd, const char *path, int flag);
long sys_renameat(int olddirfd, const char *oldpath, int newdirfd,
    const char *newpath);
long sys_linkat(int olddirfd, const char *oldpath, int newdirfd,
    const char *newpath, int flag);
long sys_symlinkat(const char *target, int dirfd, const char *path);
long sys_readlinkat(int dirfd, const char *path, char *buf, size_t size);
long sys_fchmodat(int dirfd, const char *path, mode_t mode, int flag);
long sys_fchownat(int dirfd, const char *path, uid_t uid, gid_t gid,
    int flag);
long sys_utimensat(int dirfd, const char *path,
    const struct __k_timespec *times, int flag);

long sys_pipe2(int *fds, int flags);
long sys_dup3(int oldfd, int newfd, int flags);
long sys_statfs(const char *path, struct __k_statfs *sf);
struct __k_siginfo;
long sys_sigtimedwait(const sigset_t *set, struct __k_siginfo *info,
    const struct __k_timespec *timeout);
struct __k_itimerval;
long sys_getitimer(int which, struct __k_itimerval *v);
long sys_setitimer(int which, const struct __k_itimerval *new,
    struct __k_itimerval *old);
long sys_fstatfs(int fd, struct __k_statfs *sf);
long sys_inotify_init1(int flags);
long sys_inotify_add_watch(int fd, const char *path, uint32_t mask);
long sys_inotify_rm_watch(int fd, int wd);
long sys_pread(int fd, void *buf, size_t n, uint32_t lo, uint32_t hi);
long sys_pwrite(int fd, const void *buf, size_t n, uint32_t lo, uint32_t hi);

/* sys_socket.c */
struct __k_iovec;
struct __k_msghdr;
long sys_socket(int domain, int type, int proto);
long sys_socketpair(int domain, int type, int proto, int *sv);
long sys_bind(int fd, const void *addr, unsigned len);
long sys_listen(int fd, int backlog);
long sys_accept4(int fd, void *addr, unsigned *len, int flags);
long sys_connect(int fd, const void *addr, unsigned len);
long sys_getsockname(int fd, void *addr, unsigned *len);
long sys_getpeername(int fd, void *addr, unsigned *len);
long sys_sendmsg(int fd, const struct __k_msghdr *msg, int flags);
long sys_recvmsg(int fd, struct __k_msghdr *msg, int flags);
long sys_shutdown(int fd, int how);
long sys_setsockopt(int fd, int level, int name, const void *val,
    unsigned len);
long sys_getsockopt(int fd, int level, int name, void *val, unsigned *len);
long sys_readv(int fd, const struct __k_iovec *iov, int n);
long sys_writev(int fd, const struct __k_iovec *iov, int n);

/* sys_thread.c */
struct __k_timespec;
long sys_futex(uintptr_t uaddr, int op, uint32_t val,
    const struct __k_timespec *timeout);
long sys_thread_create(uintptr_t stack, uintptr_t tls, uintptr_t clear_tid);
long sys_thread_exit(void);
long sys_set_tls(uintptr_t base);
long sys_gettid(void);
long sys_tgkill(pid_t tgid, pid_t tid, int sig);

/* sys_mm.c */
long sys_mmap(uintptr_t addr, size_t len, int prot, int flags, int fd,
    uint32_t pgoff);
long sys_munmap(uintptr_t addr, size_t len);
long sys_mprotect(uintptr_t addr, size_t len, int prot);
long sys_msync(uintptr_t addr, size_t len, int flags);
long sys_madvise(uintptr_t addr, size_t len, int advice);

/* sys_poll.c */
long sys_poll(struct __k_pollfd *fds, unsigned nfds, int timeout_ms);

/* sys_resource.c */
long sys_getrlimit(int resource, struct __k_rlimit *lim);
long sys_setrlimit(int resource, const struct __k_rlimit *lim);
long sys_getrusage(int who, struct __k_rusage *ru);
long sys_setreuid(uid_t ruid, uid_t euid);
long sys_setregid(gid_t rgid, gid_t egid);

#endif
