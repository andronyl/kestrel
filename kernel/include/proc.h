/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _PROC_H
#define _PROC_H

#include <kernel.h>
#include <mm.h>
#include <trap.h>

#include <abi/resource.h>
#include <abi/signal.h>
#include <abi/time.h>

#define NPROC		256	/* threads, not just processes */
#define OPEN_MAX	256
#define KSTACK_SIZE	16384
#define PROC_NAME_MAX	16
#define FPU_STATE_SIZE	108

struct file;
struct inode;
struct tty;

/* Callee-saved registers, as pushed by swtch() in arch/i386/switch.S. */
struct context {
	uint32_t edi;
	uint32_t esi;
	uint32_t ebx;
	uint32_t ebp;
	uint32_t eip;
};

enum proc_state {
	P_UNUSED,
	P_EMBRYO,
	P_RUNNABLE,
	P_RUNNING,
	P_SLEEPING,
	P_STOPPED,
	P_ZOMBIE,
};

/* What a stopped or continued child has to tell waitpid(). */
enum wait_event {
	WEV_NONE,
	WEV_STOPPED,
	WEV_CONTINUED,
};

struct cred {
	uid_t	uid, euid, suid;
	gid_t	gid, egid, sgid;
};

/* Descriptor table, shared by the threads of a process. */
struct fdtable {
	unsigned	refs;
	struct file	*file[OPEN_MAX];
	uint8_t		flags[OPEN_MAX];
};

/* Signal dispositions, shared by the threads of a process. */
struct sighand {
	unsigned	refs;
	struct __k_sigaction action[_NSIG];
};

/*
 * A thread.  The threads of a process share an address space, descriptor
 * table and signal dispositions, and the process's identity (tgid, the
 * leader's pid).  Process attributes kept here (credentials, working
 * directory, limits, process group, terminal) are copies that the
 * system calls changing them update in every thread (proc_sync_group).
 */
struct proc {
	enum proc_state	state;
	pid_t		pid;		/* thread id */
	pid_t		tgid;		/* process id: the leader's pid */
	struct proc	*leader;
	pid_t		pgid;
	pid_t		sid;
	struct proc	*parent;
	char		name[PROC_NAME_MAX];
	char		*exe;		/* absolute path of the program, or NULL */

	struct addrspace *as;
	void		*kstack;
	struct trapframe *tf;
	struct context	*context;
	int		syscall_nr;	/* for restarting after a signal */
	bool		need_reap;	/* zombie whose memory is not yet freed */
	bool		autoreap;	/* parent does not wait for us */

	/* Sleeping */
	const void	*chan;
	bool		interruptible;
	uint64_t	wake_tick;	/* timed sleeps; 0 if none */

	/* Threads.  nthreads and group_exiting are kept in the leader. */
	unsigned	nthreads;	/* live threads in the process */
	bool		group_exiting;
	uintptr_t	tls_base;	/* %gs base: the thread pointer */
	uintptr_t	clear_tid;	/* zeroed and woken at thread exit */

	/* Exit and job control reporting */
	int		exit_status;
	enum wait_event	wait_event;
	int		stop_sig;

	/* Files */
	struct fdtable	*fdt;
	struct inode	*cwd;
	/* During an *at() call: where relative paths start, for the first
	 * and (renameat, linkat) second path. */
	struct inode	*at_base, *at_base2;
	mode_t		umask;
	struct tty	*ctty;
	struct cred	cred;

	/* Signals */
	sigset_t	sig_pending;
	sigset_t	sig_blocked;
	sigset_t	sig_saved_mask;	/* restored after sigsuspend() */
	bool		sig_restore_mask;
	sigset_t	sig_waiting;	/* sigtimedwait(): wake for these */
	struct sighand	*sighand;
	struct __k_siginfo sig_info[_NSIG];	/* for each pending signal */
	/*
	 * Interval timers, in ticks, kept in the leader.  ITIMER_REAL (and
	 * alarm()) is a deadline; the other two count down as the process
	 * runs.  An interval of 0 means the timer does not rearm.
	 */
	uint64_t	real_deadline;
	uint32_t	real_interval;
	uint32_t	virt_left, virt_interval;
	uint32_t	prof_left, prof_interval;

	uint8_t		fpu[FPU_STATE_SIZE] __attribute__((aligned(16)));

	struct __k_rlimit rlim[RLIM_NLIMITS];

	/* Accounting, in ticks */
	uint32_t	utime, stime;
	uint32_t	cutime, cstime;
};

extern struct proc *current;
extern struct proc ptable[NPROC];

void proc_init(void);
struct proc *proc_alloc(void);
struct proc *proc_find(pid_t pid);
void proc_set_name(struct proc *p, const char *path);
void proc_set_exe(struct proc *p, char *exe);
void proc_spawn_init(const char *path);
void proc_dump(void);
__noreturn void proc_exit(int status);
__noreturn void thread_exit(void);
pid_t proc_fork(void);
pid_t thread_create(uintptr_t stack, uintptr_t tls, uintptr_t clear_tid);
void proc_sync_group(struct proc *p);
void proc_kill_other_threads(void);
#define for_each_thread(t, p) \
	for (struct proc *t = ptable; t < &ptable[NPROC]; t++) \
		if (t->state != P_UNUSED && t->state != P_EMBRYO && \
		    t->tgid == (p)->tgid && t->state != P_ZOMBIE)

/* fs/file.c: descriptor tables */
struct fdtable *fdt_alloc(void);
struct fdtable *fdt_copy(struct fdtable *src);
void fdt_put(struct fdtable *t, pid_t owner);

pid_t proc_wait(pid_t pid, int *status, int options, struct __k_tms *usage);

/* Scheduling */
__noreturn void scheduler(void);
void yield(void);
void sched(void);
int sleep_on(const void *chan, bool interruptible);
int sleep_on_deadline(const void *chan, bool interruptible, uint64_t deadline);
int sleep_until(uint64_t tick);
void wakeup(const void *chan);
extern const char poll_chan;	/* poll() sleeps here; every wakeup reaches it */
void sched_tick(struct trapframe *tf);
int wakeup_n(const void *chan, int n);
int futex_wake_addr(uintptr_t uaddr, int n);
extern volatile bool need_resched;

/* Signals (proc/signal.c) */
#define SIGBIT(sig)	(1u << ((sig) - 1))
int signal_send(struct proc *p, int sig);
int signal_send_info(struct proc *p, int sig, const struct __k_siginfo *info);
int signal_send_thread(struct proc *p, int sig, const struct __k_siginfo *info);
void signal_force(struct proc *p, int sig, int code, uintptr_t addr);
int signal_send_pgrp(pid_t pgid, int sig);
bool signal_pending(struct proc *p);
void signal_deliver(struct trapframe *tf);
void signal_exec_reset(struct proc *p);
bool signal_ignored(struct proc *p, int sig);
bool signal_blocked(struct proc *p, int sig);
void signal_check_alarms(void);
void signal_charge_timers(struct proc *p, bool user);

/* arch/i386/fpu.c */
void fpu_init(void);
void fpu_save(struct proc *p);
void fpu_restore(struct proc *p);
void fpu_reset(struct proc *p);
void fpu_fork(struct proc *child);

/* proc.c: resource limits */
void rlimit_defaults(struct proc *p);
uint64_t rlimit_cur(struct proc *p, int resource);

/* exec.c */
int do_execve(const char *path, char *const argv[], char *const envp[]);

#endif
