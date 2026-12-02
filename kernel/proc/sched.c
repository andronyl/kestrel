/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * Round-robin scheduler, sleep and wakeup.
 *
 * The scheduler runs in its own context on the boot stack.  A process
 * gives up the CPU by switching back to it with sched(), always with
 * interrupts disabled; the scheduler picks the next runnable process and
 * switches to that.  The kernel itself is never preempted: the timer only
 * sets need_resched, which is acted on when returning to user mode.
 */
#include <proc.h>
#include <x86.h>

#define TIME_SLICE	5	/* ticks */

void swtch(struct context **save, struct context *load);

volatile bool need_resched;
static struct context *sched_context;
static unsigned slice_left;

static struct proc *pick_next(void)
{
	static unsigned last;

	for (unsigned n = 1; n <= NPROC; n++) {
		struct proc *p = &ptable[(last + n) % NPROC];
		if (p->state == P_RUNNABLE) {
			last = p - ptable;
			return p;
		}
	}
	return NULL;
}

/*
 * A process that has exited cannot free the stack it is running on, so
 * the scheduler releases its resources once it has switched away.
 */
static void release_zombie(struct proc *p)
{
	proc_set_exe(p, NULL);
	as_put(p->as);
	p->as = NULL;
	kfree(p->kstack);
	p->kstack = NULL;
	p->need_reap = false;
	if (p->autoreap)
		p->state = P_UNUSED;
}

void scheduler(void)
{
	for (;;) {
		cli();
		struct proc *p = pick_next();
		if (!p) {
			/* sti takes effect after hlt starts: no lost wakeup. */
			__asm__ volatile("sti; hlt");
			continue;
		}

		p->state = P_RUNNING;
		current = p;
		as_activate(p->as);
		tss_set_kernel_stack((uintptr_t)p->kstack + KSTACK_SIZE);
		gdt_set_tls(p->tls_base);
		slice_left = TIME_SLICE;
		need_resched = false;
		fpu_restore(p);

		swtch(&sched_context, p->context);

		write_cr3(V2P(kernel_pgdir));
		current = NULL;
		if (p->state == P_ZOMBIE && p->need_reap)
			release_zombie(p);
		else
			fpu_save(p);
	}
}

void sched(void)
{
	assert(!(read_eflags() & EFLAGS_IF));
	assert(current->state != P_RUNNING);
	swtch(&current->context, sched_context);
}

void yield(void)
{
	uint32_t flags = irq_save();

	current->state = P_RUNNABLE;
	sched();
	irq_restore(flags);
}

/*
 * Block until wakeup(chan), a signal (if interruptible) or the deadline
 * tick passes (if non-zero).  Callers re-check their condition in a loop.
 *
 * A condition that an interrupt handler can change must be tested with
 * interrupts disabled, or the wakeup could slip in between the test and
 * the sleep.
 */
int sleep_on_deadline(const void *chan, bool interruptible, uint64_t deadline)
{
	struct proc *p = current;
	uint32_t flags = irq_save();
	int ret = 0;

	if (interruptible && signal_pending(p)) {
		ret = -ERESTARTSYS;
		goto out;
	}
	p->chan = chan;
	p->interruptible = interruptible;
	p->wake_tick = deadline;
	p->state = P_SLEEPING;
	sched();
	p->chan = NULL;
	p->wake_tick = 0;
	if (interruptible && signal_pending(p))
		ret = -ERESTARTSYS;
out:
	irq_restore(flags);
	return ret;
}

int sleep_on(const void *chan, bool interruptible)
{
	return sleep_on_deadline(chan, interruptible, 0);
}

int sleep_until(uint64_t tick)
{
	static const char timer_chan;

	while (ticks < tick) {
		int err = sleep_on_deadline(&timer_chan, true, tick);
		if (err)
			return err;
	}
	return 0;
}

const char poll_chan;

/*
 * Wake everything sleeping on chan.  Processes in poll() are woken by
 * every wakeup: they re-check their descriptors and go back to sleep if
 * nothing changed, which is cheaper than tracking what each one waits
 * for and can never lose an event.
 */
void wakeup(const void *chan)
{
	uint32_t flags = irq_save();

	for (struct proc *p = ptable; p < &ptable[NPROC]; p++)
		if (p->state == P_SLEEPING &&
		    (p->chan == chan || p->chan == &poll_chan))
			p->state = P_RUNNABLE;
	irq_restore(flags);
}

/* Wake at most n sleepers on chan (not pollers); returns how many. */
int wakeup_n(const void *chan, int n)
{
	uint32_t flags = irq_save();
	int woken = 0;

	for (struct proc *p = ptable; p < &ptable[NPROC] && woken < n; p++) {
		if (p->state == P_SLEEPING && p->chan == chan) {
			p->state = P_RUNNABLE;
			woken++;
		}
	}
	irq_restore(flags);
	return woken;
}

/* RLIMIT_CPU: SIGXCPU each second over the soft limit, then SIGKILL. */
static void check_cpu_limit(struct proc *p)
{
	uint64_t used = (p->utime + p->stime) / HZ;
	const struct __k_rlimit *rl = &p->rlim[RLIMIT_CPU];

	if (rl->rlim_cur == RLIM_INFINITY || (p->utime + p->stime) % HZ)
		return;
	if (used >= rl->rlim_max)
		signal_send(p, SIGKILL);
	else if (used >= rl->rlim_cur)
		signal_send(p, SIGXCPU);
}

/* Timer interrupt. */
void sched_tick(struct trapframe *tf)
{
	ticks++;

	if (current) {
		if (trap_from_user(tf))
			current->utime++;
		else
			current->stime++;
		signal_charge_timers(current->leader, trap_from_user(tf));
		if (slice_left && --slice_left == 0)
			need_resched = true;
		check_cpu_limit(current);
	}

	for (struct proc *p = ptable; p < &ptable[NPROC]; p++)
		if (p->state == P_SLEEPING && p->wake_tick &&
		    p->wake_tick <= ticks)
			p->state = P_RUNNABLE;

	signal_check_alarms();
}
