/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * System call numbers.  The calling convention is "int $0x80" with the
 * number in %eax and up to five arguments in %ebx, %ecx, %edx, %esi and
 * %edi.  The result comes back in %eax; values in [-4095, -1] are negated
 * errno codes.
 *
 * Numbers are append-only: never reuse or renumber an entry.
 */
#ifndef _ABI_SYSCALL_H
#define _ABI_SYSCALL_H

#define SYS_exit		1
#define SYS_fork		2
#define SYS_read		3
#define SYS_write		4
#define SYS_open		5
#define SYS_close		6
#define SYS_waitpid		7
#define SYS_execve		8
#define SYS_chdir		9
#define SYS_fchdir		10
#define SYS_getcwd		11
#define SYS_getpid		12
#define SYS_getppid		13
#define SYS_lseek		14
#define SYS_dup			15
#define SYS_dup2		16
#define SYS_pipe		17
#define SYS_brk			18
#define SYS_kill		19
#define SYS_sigaction		20
#define SYS_sigprocmask		21
#define SYS_sigreturn		22
#define SYS_sigpending		23
#define SYS_sigsuspend		24
#define SYS_stat		25
#define SYS_fstat		26
#define SYS_lstat		27
#define SYS_mkdir		28
#define SYS_rmdir		29
#define SYS_unlink		30
#define SYS_link		31
#define SYS_rename		32
#define SYS_getdents		33
#define SYS_ioctl		34
#define SYS_fcntl		35
#define SYS_nanosleep		36
#define SYS_clock_gettime	37
#define SYS_uname		38
#define SYS_getuid		39
#define SYS_geteuid		40
#define SYS_getgid		41
#define SYS_getegid		42
#define SYS_setpgid		43
#define SYS_getpgid		44
#define SYS_setsid		45
#define SYS_getsid		46
#define SYS_umask		47
#define SYS_access		48
#define SYS_ftruncate		49
#define SYS_truncate		50
#define SYS_chmod		51
#define SYS_fchmod		52
#define SYS_sched_yield		53
#define SYS_alarm		54
#define SYS_pause		55
#define SYS_times		56
#define SYS_setuid		57
#define SYS_setgid		58
#define SYS_utimens		59
#define SYS_symlink		60
#define SYS_readlink		61
#define SYS_mknod		62
#define SYS_chown		63
#define SYS_fchown		64

#define NR_SYSCALLS		65

#endif
