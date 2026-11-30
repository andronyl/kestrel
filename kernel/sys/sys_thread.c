/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * Threads: creation and exit, the thread pointer, and futexes.
 *
 * A futex is a user word that threads sleep on.  The sleep channel is
 * the word's physical address (as a kernel pointer), so it works within
 * a process and across processes sharing the memory alike.  Writing
 * through uaccess_ok() first breaks any copy-on-write sharing, so the
 * address is stable.
 */
#include <proc.h>
#include <sys.h>
#include <x86.h>

#include <abi/time.h>
#include <abi/wait.h>

#define FUTEX_WAIT		0
#define FUTEX_WAKE		1
#define FUTEX_PRIVATE_FLAG	128
#define FUTEX_CLOCK_REALTIME	256

static const void *futex_key(uintptr_t uaddr)
{
	if ((uaddr & 3) || uaccess_ok((void *)uaddr, 4, true))
		return NULL;
	pte_t *pte = as_walk(current->as, uaddr, false);
	return (const char *)P2V(PTE_ADDR(*pte)) + (uaddr & (PAGE_SIZE - 1));
}

int futex_wake_addr(uintptr_t uaddr, int n)
{
	const void *key = futex_key(uaddr);

	return key ? wakeup_n(key, n) : -EFAULT;
}

long sys_futex(uintptr_t uaddr, int op, uint32_t val,
    const struct __k_timespec *utimeout)
{
	const void *key = futex_key(uaddr);
	struct __k_timespec ts;
	uint64_t deadline = 0;
	int err;

	if (!key)
		return -EFAULT;
	switch (op & ~(FUTEX_PRIVATE_FLAG | FUTEX_CLOCK_REALTIME)) {
	case FUTEX_WAIT:
		if (utimeout) {
			if (copy_from_user(&ts, utimeout, sizeof(ts)))
				return -EFAULT;
			if (ts.tv_sec < 0 || ts.tv_nsec < 0 ||
			    ts.tv_nsec >= 1000000000)
				return -EINVAL;
			deadline = ticks + 1 + (uint64_t)ts.tv_sec * HZ +
			    ts.tv_nsec / (1000000000 / HZ);
		}
		/* No preemption: nothing can change the word before we sleep. */
		if (*(volatile uint32_t *)key != val)
			return -EAGAIN;
		err = sleep_on_deadline(key, true, deadline);
		if (err)
			return -EINTR;
		if (deadline && ticks >= deadline)
			return -ETIMEDOUT;
		return 0;
	case FUTEX_WAKE:
		return wakeup_n(key, (int)val < 0 ? NPROC : (int)val);
	default:
		return -ENOSYS;
	}
}

/*
 * Start a thread on a new stack.  Returns its id to the caller and 0 to
 * the new thread.  clear_tid, if set, is zeroed and woken at its exit.
 */
long sys_thread_create(uintptr_t stack, uintptr_t tls, uintptr_t clear_tid)
{
	if (stack & 3)
		return -EINVAL;
	return thread_create(stack, tls, clear_tid);
}

long sys_thread_exit(void)
{
	thread_exit();
}

/* Set the calling thread's thread pointer, the base of %gs. */
long sys_set_tls(uintptr_t base)
{
	current->tls_base = base;
	gdt_set_tls(base);
	return SEL(SEG_UTLS, DPL_USER);
}

long sys_gettid(void)
{
	return current->pid;
}

long sys_tgkill(pid_t tgid, pid_t tid, int sig)
{
	struct proc *p = proc_find(tid);
	struct __k_siginfo info = {
		.si_signo = sig, .si_code = SI_TKILL, .si_pid = current->tgid,
		.si_uid = current->cred.uid,
	};

	if (sig < 0 || sig >= _NSIG)
		return -EINVAL;
	if (!p || p->tgid != tgid || p->state == P_ZOMBIE)
		return -ESRCH;
	if (current->cred.euid != 0 && current->cred.uid != p->cred.uid &&
	    current->cred.euid != p->cred.uid)
		return -EPERM;
	return signal_send_thread(p, sig, &info);
}
