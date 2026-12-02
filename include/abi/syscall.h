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
#define SYS_poll		65
#define SYS_getrlimit		66
#define SYS_setrlimit		67
#define SYS_getrusage		68
#define SYS_setreuid		69
#define SYS_setregid		70
#define SYS_statvfs		71
#define SYS_fstatvfs		72
#define SYS_openat		73
#define SYS_fstatat		74
#define SYS_faccessat		75
#define SYS_mkdirat		76
#define SYS_mknodat		77
#define SYS_unlinkat		78
#define SYS_renameat		79
#define SYS_linkat		80
#define SYS_symlinkat		81
#define SYS_readlinkat		82
#define SYS_fchmodat		83
#define SYS_fchownat		84
#define SYS_utimensat		85
#define SYS_mmap		86	/* the offset argument is in pages */
#define SYS_munmap		87
#define SYS_mprotect		88
#define SYS_msync		89
#define SYS_madvise		90
#define SYS_pread		91
#define SYS_pwrite		92
#define SYS_socket		93
#define SYS_socketpair		94
#define SYS_bind		95
#define SYS_listen		96
#define SYS_accept4		97
#define SYS_connect		98
#define SYS_getsockname		99
#define SYS_getpeername		100
#define SYS_sendmsg		101
#define SYS_recvmsg		102
#define SYS_shutdown		103
#define SYS_setsockopt		104
#define SYS_getsockopt		105
#define SYS_readv		106
#define SYS_writev		107
#define SYS_thread_create	108
#define SYS_thread_exit		109
#define SYS_set_tls		110
#define SYS_gettid		111
#define SYS_tgkill		112
#define SYS_futex		113
#define SYS_pipe2		114
#define SYS_dup3		115
#define SYS_inotify_init1	116
#define SYS_inotify_add_watch	117
#define SYS_inotify_rm_watch	118
#define SYS_statfs		130
#define SYS_fstatfs		131
#define SYS_getitimer		132
#define SYS_setitimer		133
#define SYS_sigtimedwait	134

#define NR_SYSCALLS		150

#endif
