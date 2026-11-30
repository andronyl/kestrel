/* SPDX-License-Identifier: BSD-2-Clause */
#include <proc.h>
#include <syscall.h>
#include <sys.h>

#include <abi/syscall.h>

/*
 * Handlers are declared with their real parameter types in sys.h.  All
 * arguments travel in 32-bit registers and every handler uses the cdecl
 * convention, so calling them through a six-argument pointer is safe on
 * this architecture; the cast is confined to this table.  The sixth
 * argument travels in %ebp.
 */
typedef long (*syscall_fn)(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t,
    uint32_t);
#define S(name)	[SYS_##name] = (syscall_fn)(void *)sys_##name

static const syscall_fn syscall_table[NR_SYSCALLS] = {
	S(exit), S(fork), S(read), S(write), S(open), S(close),
	S(waitpid), S(execve), S(chdir), S(fchdir), S(getcwd), S(getpid),
	S(getppid), S(lseek), S(dup), S(dup2), S(pipe), S(brk), S(kill),
	S(sigaction), S(sigprocmask), S(sigreturn), S(sigpending),
	S(sigsuspend), S(stat), S(fstat), S(lstat), S(mkdir), S(rmdir),
	S(unlink), S(link), S(rename), S(getdents), S(ioctl), S(fcntl),
	S(nanosleep), S(clock_gettime), S(uname), S(getuid), S(geteuid),
	S(getgid), S(getegid), S(setpgid), S(getpgid), S(setsid), S(getsid),
	S(umask), S(access), S(ftruncate), S(truncate), S(chmod), S(fchmod),
	S(sched_yield), S(alarm), S(pause), S(times), S(setuid), S(setgid),
	S(utimens), S(symlink), S(readlink), S(mknod), S(chown), S(fchown),
	S(poll), S(getrlimit), S(setrlimit), S(getrusage), S(setreuid),
	S(setregid), S(statvfs), S(fstatvfs), S(openat), S(fstatat),
	S(faccessat), S(mkdirat), S(mknodat), S(unlinkat), S(renameat),
	S(linkat), S(symlinkat), S(readlinkat), S(fchmodat), S(fchownat),
	S(utimensat), S(mmap), S(munmap), S(mprotect), S(msync), S(madvise),
	S(pread), S(pwrite), S(socket), S(socketpair), S(bind), S(listen),
	S(accept4), S(connect), S(getsockname), S(getpeername), S(sendmsg),
	S(recvmsg), S(shutdown), S(setsockopt), S(getsockopt), S(readv),
	S(writev),
};

void syscall_dispatch(struct trapframe *tf)
{
	uint32_t nr = tf->eax;
	long ret;

	current->syscall_nr = nr;
	if (nr < NR_SYSCALLS && syscall_table[nr])
		ret = syscall_table[nr](tf->ebx, tf->ecx, tf->edx, tf->esi,
		    tf->edi, tf->ebp);
	else
		ret = -ENOSYS;
	tf->eax = ret;
}
