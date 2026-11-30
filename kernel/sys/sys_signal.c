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

long sys_pause(void)
{
	while (sleep_on(&current->sig_pending, true) == 0)
		;
	return -ERESTARTNOHAND;
}

long sys_alarm(unsigned seconds)
{
	struct proc *p = current;
	unsigned remaining = 0;

	if (p->alarm_tick > ticks)
		remaining = (p->alarm_tick - ticks + HZ - 1) / HZ;
	p->alarm_tick = seconds ? ticks + (uint64_t)seconds * HZ : 0;
	return remaining;
}
