/* SPDX-License-Identifier: BSD-2-Clause */
#include <proc.h>
#include <tty.h>
#include <vfs.h>
#include <x86.h>

#include <abi/wait.h>

#define PID_MAX		32768

struct proc ptable[NPROC];
struct proc *current;
static struct proc *initproc;
static pid_t last_pid;

void proc_init(void)
{
	memset(ptable, 0, sizeof(ptable));
}

struct proc *proc_find(pid_t pid)
{
	for (struct proc *p = ptable; p < &ptable[NPROC]; p++)
		if (p->state != P_UNUSED && p->pid == pid)
			return p;
	return NULL;
}

/* A pid may not be reused while it still names a process group or session. */
static bool pid_in_use(pid_t pid)
{
	for (struct proc *p = ptable; p < &ptable[NPROC]; p++)
		if (p->state != P_UNUSED &&
		    (p->pid == pid || p->pgid == pid || p->sid == pid))
			return true;
	return false;
}

static pid_t alloc_pid(void)
{
	do {
		if (++last_pid >= PID_MAX)
			last_pid = 2;
	} while (pid_in_use(last_pid));
	return last_pid;
}

/*
 * Allocate a process slot and a kernel stack laid out so that the first
 * swtch() to it "returns" into trap_return with the trapframe at the top
 * of the stack, i.e. straight into user mode.
 */
struct proc *proc_alloc(void)
{
	struct proc *p;

	for (p = ptable; p < &ptable[NPROC]; p++)
		if (p->state == P_UNUSED)
			break;
	if (p == &ptable[NPROC])
		return NULL;

	memset(p, 0, sizeof(*p));
	p->kstack = kmalloc(KSTACK_SIZE);
	if (!p->kstack)
		return NULL;
	p->state = P_EMBRYO;
	p->pid = alloc_pid();
	fpu_reset(p);

	char *sp = (char *)p->kstack + KSTACK_SIZE;
	sp -= sizeof(struct trapframe);
	p->tf = (struct trapframe *)sp;
	memset(p->tf, 0, sizeof(*p->tf));
	p->tf->cs = SEL(SEG_UCODE, DPL_USER);
	p->tf->ds = p->tf->es = p->tf->fs = p->tf->gs = p->tf->ss =
	    SEL(SEG_UDATA, DPL_USER);
	p->tf->eflags = EFLAGS_IF | 0x2;

	sp -= sizeof(struct context);
	p->context = (struct context *)sp;
	memset(p->context, 0, sizeof(*p->context));
	p->context->eip = (uint32_t)trap_return;
	return p;
}

static void proc_free(struct proc *p)
{
	proc_set_exe(p, NULL);
	as_destroy(&p->as);
	kfree(p->kstack);
	p->state = P_UNUSED;
}

void rlimit_defaults(struct proc *p)
{
	for (int i = 0; i < RLIM_NLIMITS; i++)
		p->rlim[i].rlim_cur = p->rlim[i].rlim_max = RLIM_INFINITY;
	p->rlim[RLIMIT_NOFILE].rlim_cur = p->rlim[RLIMIT_NOFILE].rlim_max =
	    OPEN_MAX;
	p->rlim[RLIMIT_STACK].rlim_cur = p->rlim[RLIMIT_STACK].rlim_max =
	    USTACK_MAX;
	p->rlim[RLIMIT_CORE].rlim_cur = 0;
	p->rlim[RLIMIT_NPROC].rlim_cur = p->rlim[RLIMIT_NPROC].rlim_max =
	    NPROC;
}

uint64_t rlimit_cur(struct proc *p, int resource)
{
	return p->rlim[resource].rlim_cur;
}

void proc_set_name(struct proc *p, const char *path)
{
	const char *base = path;

	for (const char *s = path; *s; s++)
		if (*s == '/' && s[1])
			base = s + 1;
	strlcpy(p->name, base, sizeof(p->name));
}

/* Replace the recorded program path; takes ownership of a kmalloc'd exe. */
void proc_set_exe(struct proc *p, char *exe)
{
	kfree(p->exe);
	p->exe = exe;
}

void proc_spawn_init(const char *path)
{
	static char *const argv[] = { "init", NULL };
	static char *const envp[] = {
		"PATH=/bin:/sbin", "HOME=/root", "TERM=vt100", NULL
	};
	struct proc *p = proc_alloc();
	int err;

	if (!p)
		panic("cannot allocate init process");
	if (as_create(&p->as))
		panic("cannot allocate init address space");
	p->cwd = iget(vfs_root);
	p->umask = 022;
	rlimit_defaults(p);
	initproc = p;

	/* As is traditional, init starts with the console on fds 0-2. */
	struct file *console;
	if (vfs_open("/dev/console", O_RDWR | O_NOCTTY, 0, &console) == 0) {
		p->files[0] = console;
		p->files[1] = file_get(console);
		p->files[2] = file_get(console);
	}

	current = p;
	as_activate(&p->as);
	err = do_execve(path, argv, envp);
	write_cr3(V2P(kernel_pgdir));
	current = NULL;
	if (err)
		panic("cannot execute %s: error %d", path, err);
	p->state = P_RUNNABLE;
}

static bool over_nproc_limit(void)
{
	unsigned n = 0;

	if (current->cred.euid == 0)
		return false;
	for (struct proc *q = ptable; q < &ptable[NPROC]; q++)
		if (q->state != P_UNUSED && q->cred.uid == current->cred.uid)
			n++;
	return n >= rlimit_cur(current, RLIMIT_NPROC);
}

pid_t proc_fork(void)
{
	struct proc *p;

	if (over_nproc_limit())
		return -EAGAIN;
	p = proc_alloc();
	if (!p)
		return -EAGAIN;
	if (as_clone(&p->as, &current->as)) {
		proc_free(p);
		return -ENOMEM;
	}

	*p->tf = *current->tf;
	p->tf->eax = 0;
	fpu_fork(p);

	for (int fd = 0; fd < OPEN_MAX; fd++) {
		if (current->files[fd])
			p->files[fd] = file_get(current->files[fd]);
		p->fd_flags[fd] = current->fd_flags[fd];
	}
	p->cwd = iget(current->cwd);
	p->umask = current->umask;
	p->ctty = current->ctty;
	p->cred = current->cred;
	p->pgid = current->pgid;
	p->sid = current->sid;
	p->sig_blocked = current->sig_blocked;
	memcpy(p->rlim, current->rlim, sizeof(p->rlim));
	memcpy(p->sig_actions, current->sig_actions, sizeof(p->sig_actions));
	memcpy(p->name, current->name, sizeof(p->name));
	if (current->exe) {
		size_t len = strlen(current->exe) + 1;
		if ((p->exe = kmalloc(len)))
			memcpy(p->exe, current->exe, len);
	}
	p->parent = current;
	p->state = P_RUNNABLE;
	return p->pid;
}

static bool parent_ignores_children(struct proc *parent)
{
	const struct __k_sigaction *sa = &parent->sig_actions[SIGCHLD];

	return sa->sa_handler == __SIG_IGN || (sa->sa_flags & SA_NOCLDWAIT);
}

void proc_exit(int status)
{
	struct proc *p = current;

	if (p == initproc)
		panic("init exited with status 0x%x", status);

	fd_close_all(p);
	iput(p->cwd);
	p->cwd = NULL;

	/* A controlling process's exit hangs up its terminal. */
	if (p->ctty && p->sid == p->pid)
		tty_hangup(p->ctty);

	cli();
	bool orphans_dead = false;
	for (struct proc *q = ptable; q < &ptable[NPROC]; q++) {
		if (q->state == P_UNUSED || q->parent != p)
			continue;
		q->parent = initproc;
		if (q->state == P_ZOMBIE)
			orphans_dead = true;
	}
	if (orphans_dead)
		wakeup(initproc);

	p->exit_status = status;
	p->state = P_ZOMBIE;
	p->need_reap = true;
	p->autoreap = parent_ignores_children(p->parent);
	struct __k_siginfo info = {
		.si_signo = SIGCHLD, .si_pid = p->pid, .si_uid = p->cred.uid,
		.si_code = (status & 0x7f) == 0 ? CLD_EXITED :
		    (status & 0x80) ? CLD_DUMPED : CLD_KILLED,
		.si_status = (status & 0x7f) == 0 ? (status >> 8) & 0xff :
		    status & 0x7f,
	};
	signal_send_info(p->parent, SIGCHLD, &info);
	wakeup(p->parent);

	sched();
	panic("zombie %d scheduled", p->pid);
}

static bool wait_matches(struct proc *q, pid_t pid)
{
	if (pid > 0)
		return q->pid == pid;
	if (pid == -1)
		return true;
	if (pid == 0)
		return q->pgid == current->pgid;
	return q->pgid == -pid;
}

pid_t proc_wait(pid_t pid, int *status, int options, struct __k_tms *usage)
{
	for (;;) {
		bool have_children = false;
		uint32_t flags = irq_save();

		for (struct proc *q = ptable; q < &ptable[NPROC]; q++) {
			if (q->state == P_UNUSED || q->parent != current ||
			    q->autoreap || !wait_matches(q, pid))
				continue;
			have_children = true;

			if (q->state == P_ZOMBIE) {
				assert(!q->need_reap);
				pid_t ret = q->pid;
				*status = q->exit_status;
				current->cutime += q->utime + q->cutime;
				current->cstime += q->stime + q->cstime;
				if (usage) {
					usage->tms_utime = q->utime;
					usage->tms_stime = q->stime;
				}
				q->state = P_UNUSED;
				irq_restore(flags);
				return ret;
			}
			if ((options & WUNTRACED) &&
			    q->wait_event == WEV_STOPPED) {
				q->wait_event = WEV_NONE;
				*status = __W_STOPCODE(q->stop_sig);
				irq_restore(flags);
				return q->pid;
			}
			if ((options & WCONTINUED) &&
			    q->wait_event == WEV_CONTINUED) {
				q->wait_event = WEV_NONE;
				*status = __W_CONTINUED;
				irq_restore(flags);
				return q->pid;
			}
		}
		irq_restore(flags);

		if (!have_children)
			return -ECHILD;
		if (options & WNOHANG)
			return 0;
		int err = sleep_on(current, true);
		if (err)
			return err;
	}
}

/*
 * Print the process table on the console.  Bound to Alt+SysRq on the
 * keyboard (dev/kbd.c), for seeing what a stuck system is waiting for.
 */
void proc_dump(void)
{
	static const char *const states[] = {
		[P_UNUSED] = "unused", [P_EMBRYO] = "embryo",
		[P_RUNNABLE] = "runnable", [P_RUNNING] = "running",
		[P_SLEEPING] = "sleeping", [P_STOPPED] = "stopped",
		[P_ZOMBIE] = "zombie",
	};

	printk("  PID  PPID STATE     CHAN       EIP      NAME\n");
	for (int i = 0; i < NPROC; i++) {
		struct proc *p = &ptable[i];
		if (p->state == P_UNUSED)
			continue;
		printk("%5d %5d %-9s %08x   %08x %s%s\n", p->pid,
		    p->parent ? p->parent->pid : 0, states[p->state],
		    (unsigned)(uintptr_t)p->chan,
		    p->tf ? (unsigned)p->tf->eip : 0, p->name,
		    p->chan == &poll_chan ? " (poll)" : "");
	}
}
