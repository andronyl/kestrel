/* SPDX-License-Identifier: BSD-2-Clause */
#include <proc.h>
#include <sys.h>
#include <x86.h>

#define UNBLOCKABLE	(SIGBIT(SIGKILL) | SIGBIT(SIGSTOP))

static bool may_signal(struct proc *p)
{
	const struct cred *c = &current->cred;

	return c->euid == 0 || c->uid == p->cred.uid ||
	    c->euid == p->cred.uid || c->uid == p->cred.suid ||
	    c->euid == p->cred.suid;
}

long sys_kill(pid_t pid, int sig)
{
	bool found = false, permitted = false;
	struct __k_siginfo info = {
		.si_signo = sig, .si_code = SI_USER, .si_pid = current->tgid,
		.si_uid = current->cred.uid,
	};

	if (sig < 0 || sig >= _NSIG)
		return -EINVAL;

	if (pid > 0) {
		struct proc *p = proc_find(pid);
		if (!p)
			return -ESRCH;
		if (!may_signal(p))
			return -EPERM;
		return signal_send_info(p, sig, &info);
	}

	for (struct proc *p = ptable; p < &ptable[NPROC]; p++) {
		/* One signal per process: the group picks the thread. */
		if (p->state == P_UNUSED || p->state == P_ZOMBIE ||
		    p->pid != p->tgid)
			continue;
		if (pid == 0 && p->pgid != current->pgid)
			continue;
		if (pid < -1 && p->pgid != -pid)
			continue;
		if (pid == -1 && (p->pid == 1 || p->tgid == current->tgid))
			continue;
		found = true;
		if (may_signal(p)) {
			permitted = true;
			signal_send_info(p, sig, &info);
		}
	}
	if (!found)
		return -ESRCH;
	return permitted ? 0 : -EPERM;
}

long sys_sigaction(int sig, const struct __k_sigaction *uact,
    struct __k_sigaction *uoact)
{
	struct __k_sigaction act, *cur;

	if (sig <= 0 || sig >= _NSIG)
		return -EINVAL;
	cur = &current->sighand->action[sig];
	if (uoact && copy_to_user(uoact, cur, sizeof(*cur)))
		return -EFAULT;
	if (!uact)
		return 0;
	if (sig == SIGKILL || sig == SIGSTOP)
		return -EINVAL;
	if (copy_from_user(&act, uact, sizeof(act)))
		return -EFAULT;

	act.sa_mask &= ~UNBLOCKABLE;
	*cur = act;
	/* Setting a signal to be ignored discards it if pending. */
	if (signal_ignored(current, sig))
		current->sig_pending &= ~SIGBIT(sig);
	return 0;
}

long sys_sigprocmask(int how, const sigset_t *uset, sigset_t *uoset)
{
	sigset_t set, old = current->sig_blocked;

	if (uset) {
		if (copy_from_user(&set, uset, sizeof(set)))
			return -EFAULT;
		switch (how) {
		case SIG_BLOCK:
			current->sig_blocked |= set;
			break;
		case SIG_UNBLOCK:
			current->sig_blocked &= ~set;
			break;
		case SIG_SETMASK:
			current->sig_blocked = set;
			break;
		default:
			return -EINVAL;
		}
		current->sig_blocked &= ~UNBLOCKABLE;
	}
	if (uoset && copy_to_user(uoset, &old, sizeof(old)))
		return -EFAULT;
	return 0;
}

long sys_sigpending(sigset_t *uset)
{
	sigset_t set = current->sig_pending & current->sig_blocked;

	return copy_to_user(uset, &set, sizeof(set));
}

/*
 * pause() and sigsuspend() return only after a handler has run; if a
 * signal merely stops and continues us they go back to sleep (see
 * ERESTARTNOHAND in signal_deliver()).
 */
long sys_sigsuspend(const sigset_t *umask)
{
	sigset_t mask;

	if (copy_from_user(&mask, umask, sizeof(mask)))
		return -EFAULT;
	current->sig_saved_mask = current->sig_blocked;
	current->sig_restore_mask = true;
	current->sig_blocked = mask & ~UNBLOCKABLE;
	while (sleep_on(&current->sig_pending, true) == 0)
		;
	return -ERESTARTNOHAND;
}

/*
 * Wait for one of a set of signals (normally blocked ones) and take it
 * without running a handler.  A signal outside the set that does run a
 * handler ends the wait with EINTR; the timeout, with EAGAIN.
 */
long sys_sigtimedwait(const sigset_t *uset, struct __k_siginfo *uinfo,
    const struct __k_timespec *utimeout)
{
	struct proc *p = current;
	struct __k_timespec ts;
	uint64_t deadline = 0;
	sigset_t set;

	if (copy_from_user(&set, uset, sizeof(set)))
		return -EFAULT;
	set &= ~UNBLOCKABLE;
	if (utimeout) {
		if (copy_from_user(&ts, utimeout, sizeof(ts)))
			return -EFAULT;
		if (ts.tv_sec < 0 || ts.tv_nsec < 0 || ts.tv_nsec >= 1000000000)
			return -EINVAL;
		deadline = ticks + (uint64_t)ts.tv_sec * HZ +
		    ((uint64_t)ts.tv_nsec * HZ + 999999999) / 1000000000;
	}
	for (;;) {
		uint32_t flags = irq_save();
		sigset_t ready = p->sig_pending & set;
		if (ready) {
			int sig = __builtin_ctz(ready) + 1;
			struct __k_siginfo info = p->sig_info[sig];
			p->sig_pending &= ~SIGBIT(sig);
			p->sig_waiting = 0;
			irq_restore(flags);
			if (uinfo && copy_to_user(uinfo, &info, sizeof(info)))
				return -EFAULT;
			return sig;
		}
		if (utimeout && ticks >= deadline) {
			p->sig_waiting = 0;
			irq_restore(flags);
			return -EAGAIN;
		}
		p->sig_waiting = set;
		irq_restore(flags);
		int err = sleep_on_deadline(&p->sig_pending, true,
		    utimeout ? deadline : 0);
		if (err) {
			p->sig_waiting = 0;
			if (p->sig_pending & set)
				continue;	/* it came with something else */
			return -EINTR;
		}
	}
}

long sys_pause(void)
{
	while (sleep_on(&current->sig_pending, true) == 0)
		;
	return -ERESTARTNOHAND;
}

/* alarm() is ITIMER_REAL in whole seconds, without an interval. */
long sys_alarm(unsigned seconds)
{
	struct proc *p = current->leader;
	unsigned remaining = 0;

	if (p->real_deadline > ticks)
		remaining = (p->real_deadline - ticks + HZ - 1) / HZ;
	p->real_deadline = seconds ? ticks + (uint64_t)seconds * HZ : 0;
	p->real_interval = 0;
	return remaining;
}

#define USEC_PER_TICK	(1000000 / HZ)

/* A time to ticks, rounded up so a timer never fires early. */
static uint64_t to_ticks(const struct __k_timeval *tv)
{
	return (uint64_t)tv->tv_sec * HZ +
	    (tv->tv_usec + USEC_PER_TICK - 1) / USEC_PER_TICK;
}

static void from_ticks(uint64_t t, struct __k_timeval *tv)
{
	tv->tv_sec = t / HZ;
	tv->tv_usec = (t % HZ) * USEC_PER_TICK;
	tv->__pad = 0;
}

static int get_timer(struct proc *p, int which, struct __k_itimerval *v)
{
	uint64_t left, interval;

	switch (which) {
	case ITIMER_REAL:
		left = p->real_deadline > ticks ? p->real_deadline - ticks : 0;
		interval = p->real_interval;
		break;
	case ITIMER_VIRTUAL:
		left = p->virt_left;
		interval = p->virt_interval;
		break;
	case ITIMER_PROF:
		left = p->prof_left;
		interval = p->prof_interval;
		break;
	default:
		return -EINVAL;
	}
	from_ticks(left, &v->it_value);
	from_ticks(interval, &v->it_interval);
	return 0;
}

long sys_getitimer(int which, struct __k_itimerval *uv)
{
	struct __k_itimerval v;
	int err = get_timer(current->leader, which, &v);

	return err ? err : copy_to_user(uv, &v, sizeof(v));
}

long sys_setitimer(int which, const struct __k_itimerval *unew,
    struct __k_itimerval *uold)
{
	struct proc *p = current->leader;
	struct __k_itimerval v, old;
	int err;

	if (copy_from_user(&v, unew, sizeof(v)))
		return -EFAULT;
	if (v.it_value.tv_sec < 0 || v.it_value.tv_usec < 0 ||
	    v.it_value.tv_usec >= 1000000 || v.it_interval.tv_sec < 0 ||
	    v.it_interval.tv_usec < 0 || v.it_interval.tv_usec >= 1000000)
		return -EINVAL;
	if ((err = get_timer(p, which, &old)))
		return err;

	uint64_t value = to_ticks(&v.it_value);
	uint32_t interval = to_ticks(&v.it_interval);
	switch (which) {
	case ITIMER_REAL:
		p->real_deadline = value ? ticks + value : 0;
		p->real_interval = interval;
		break;
	case ITIMER_VIRTUAL:
		p->virt_left = value;
		p->virt_interval = interval;
		break;
	case ITIMER_PROF:
		p->prof_left = value;
		p->prof_interval = interval;
		break;
	}
	if (uold && copy_to_user(uold, &old, sizeof(old)))
		return -EFAULT;
	return 0;
}
