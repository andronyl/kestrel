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
	p->pid = p->tgid = alloc_pid();
	p->leader = p;
	p->nthreads = 1;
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

static struct sighand *sighand_copy(const struct sighand *src)
{
	struct sighand *h = kzalloc(sizeof(*h));

	if (h) {
		if (src)
			*h = *src;
		h->refs = 1;
	}
	return h;
}

static void sighand_put(struct sighand *h)
{
	if (h && --h->refs == 0)
		kfree(h);
}

/* Undo proc_alloc() and whatever of fork() had been done. */
static void proc_free(struct proc *p)
{
	proc_set_exe(p, NULL);
	as_put(p->as);
	p->as = NULL;
	fdt_put(p->fdt, p->tgid);
	p->fdt = NULL;
	sighand_put(p->sighand);
	p->sighand = NULL;
	if (p->cwd)
		iput(p->cwd);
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
		"PATH=/bin:/sbin:/usr/bin:/usr/sbin", "HOME=/root", "TERM=vt100", NULL
	};
	struct proc *p = proc_alloc();
	int err;

	if (!p)
		panic("cannot allocate init process");
	if (!(p->as = as_alloc()) || !(p->fdt = fdt_alloc()) ||
	    !(p->sighand = sighand_copy(NULL)))
		panic("cannot allocate init process");
	p->cwd = iget(vfs_root);
	p->umask = 022;
	rlimit_defaults(p);
	initproc = p;

	/* As is traditional, init starts with the console on fds 0-2. */
	struct file *console;
	if (vfs_open("/dev/console", O_RDWR | O_NOCTTY, 0, &console) == 0) {
		p->fdt->file[0] = console;
		p->fdt->file[1] = file_get(console);
		p->fdt->file[2] = file_get(console);
	}

	current = p;
	as_activate(p->as);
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

/* Copy the process-wide attributes kept in each thread. */
static void copy_attrs(struct proc *p, struct proc *from)
{
	p->cwd = iget(from->cwd);
	p->umask = from->umask;
	p->ctty = from->ctty;
	p->cred = from->cred;
	p->pgid = from->pgid;
	p->sid = from->sid;
	memcpy(p->rlim, from->rlim, sizeof(p->rlim));
	memcpy(p->name, from->name, sizeof(p->name));
	if (from->exe) {
		size_t len = strlen(from->exe) + 1;
		if ((p->exe = kmalloc(len)))
			memcpy(p->exe, from->exe, len);
	}
}

/*
 * After a system call changes a process attribute in one thread, copy it
 * to the others.
 */
void proc_sync_group(struct proc *p)
{
	for_each_thread(t, p) {
		if (t == p)
			continue;
		if (t->cwd != p->cwd) {
			iput(t->cwd);
			t->cwd = iget(p->cwd);
		}
		t->umask = p->umask;
		t->ctty = p->ctty;
		t->cred = p->cred;
		t->pgid = p->pgid;
		t->sid = p->sid;
		memcpy(t->rlim, p->rlim, sizeof(p->rlim));
	}
}

pid_t proc_fork(void)
{
	struct proc *p;

	if (over_nproc_limit())
		return -EAGAIN;
	p = proc_alloc();
	if (!p)
		return -EAGAIN;
	if (!(p->as = kzalloc(sizeof(*p->as))) ||
	    as_clone(p->as, current->as)) {
		kfree(p->as);
		p->as = NULL;
		proc_free(p);
		return -ENOMEM;
	}
	p->as->refs = 1;
	if (!(p->fdt = fdt_copy(current->fdt)) ||
	    !(p->sighand = sighand_copy(current->sighand))) {
		proc_free(p);
		return -ENOMEM;
	}

	/* Only the calling thread is copied. */
	*p->tf = *current->tf;
	p->tf->eax = 0;
	fpu_fork(p);
	p->tls_base = current->tls_base;
	copy_attrs(p, current);
	p->sig_blocked = current->sig_blocked;
	p->parent = current->leader;
	p->state = P_RUNNABLE;
	return p->pid;
}

/*
 * A new thread in the caller's process.  It starts where the caller
 * returns, with %eax = 0, on the given stack and thread pointer.
 */
pid_t thread_create(uintptr_t stack, uintptr_t tls, uintptr_t clear_tid)
{
	struct proc *L = current->leader;
	struct proc *p;

	if (L->group_exiting)
		return -EAGAIN;
	if (!(p = proc_alloc()))
		return -EAGAIN;
	p->tgid = current->tgid;
	p->leader = L;
	p->nthreads = 0;
	p->as = current->as;
	p->as->refs++;
	p->fdt = current->fdt;
	p->fdt->refs++;
	p->sighand = current->sighand;
	p->sighand->refs++;

	*p->tf = *current->tf;
	p->tf->eax = 0;
	p->tf->esp = stack;
	fpu_fork(p);
	p->tls_base = tls;
	p->clear_tid = clear_tid;
	copy_attrs(p, current);
	p->sig_blocked = current->sig_blocked;
	p->parent = L->parent;
	L->nthreads++;
	p->state = P_RUNNABLE;
	return p->pid;
}

static bool parent_ignores_children(struct proc *parent)
{
	const struct __k_sigaction *sa = &parent->sighand->action[SIGCHLD];

	return sa->sa_handler == __SIG_IGN || (sa->sa_flags & SA_NOCLDWAIT);
}

/* The last thread is gone: the process becomes a zombie for its parent. */
static void process_exit(struct proc *L)
{
	if (L == initproc)
		panic("init exited with status 0x%x", L->exit_status);

	/* A controlling process's exit hangs up its terminal. */
	if (L->ctty && L->sid == L->tgid)
		tty_hangup(L->ctty);

	bool orphans_dead = false;
	for (struct proc *q = ptable; q < &ptable[NPROC]; q++) {
		if (q->state == P_UNUSED || q->parent != L || q->tgid == L->tgid)
			continue;
		q->parent = initproc;
		if (q->state == P_ZOMBIE)
			orphans_dead = true;
	}
	if (orphans_dead)
		wakeup(initproc);

	int status = L->exit_status;
	L->autoreap = parent_ignores_children(L->parent);
	struct __k_siginfo info = {
		.si_signo = SIGCHLD, .si_pid = L->tgid, .si_uid = L->cred.uid,
		.si_code = (status & 0x7f) == 0 ? CLD_EXITED :
		    (status & 0x80) ? CLD_DUMPED : CLD_KILLED,
		.si_status = (status & 0x7f) == 0 ? (status >> 8) & 0xff :
		    status & 0x7f,
	};
	signal_send_info(L->parent, SIGCHLD, &info);
	wakeup(L->parent);
}

/*
 * End the calling thread.  The last thread out ends the process, whose
 * status is the leader's exit_status.
 */
void thread_exit(void)
{
	struct proc *p = current, *L = p->leader;

	/* pthread_join() waits for this word to become zero. */
	if (p->clear_tid && L->nthreads > 1) {
		uint32_t zero = 0;
		if (copy_to_user((void *)p->clear_tid, &zero, sizeof(zero)) == 0)
			futex_wake_addr(p->clear_tid, 1);
	}

	fdt_put(p->fdt, p->tgid);
	p->fdt = NULL;
	sighand_put(p->sighand);
	p->sighand = NULL;
	iput(p->cwd);
	p->cwd = NULL;

	cli();
	p->state = P_ZOMBIE;
	p->need_reap = true;
	if (p != L)
		p->autoreap = true;	/* threads are not waited for */
	if (--L->nthreads == 0)
		process_exit(L);
	wakeup(L);			/* execve() may be waiting for us */

	sched();
	panic("zombie %d scheduled", p->pid);
}

/*
 * End the whole process with the given status.  If it is already ending
 * (or another thread is in execve), just this thread goes.
 */
void proc_exit(int status)
{
	struct proc *L = current->leader;

	if (!L->group_exiting) {
		L->group_exiting = true;
		L->exit_status = status;
		proc_kill_other_threads();
	}
	thread_exit();
}

/* SIGKILL every other thread of the caller's process. */
void proc_kill_other_threads(void)
{
	struct __k_siginfo info = { .si_signo = SIGKILL, .si_code = SI_KERNEL };

	for_each_thread(t, current)
		if (t != current)
			signal_send_thread(t, SIGKILL, &info);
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
			if (q->state == P_UNUSED || q->parent != current->leader ||
			    q->pid != q->tgid || q->autoreap ||
			    !wait_matches(q, pid))
				continue;
			have_children = true;

			if (q->state == P_ZOMBIE && q->nthreads == 0) {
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
		int err = sleep_on(current->leader, true);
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
