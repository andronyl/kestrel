/* SPDX-License-Identifier: BSD-2-Clause */
#include <proc.h>
#include <sys.h>
#include <vfs.h>
#include <x86.h>

#include <abi/poll.h>

static int scan(struct __k_pollfd *fds, unsigned nfds)
{
	int ready = 0;

	for (unsigned i = 0; i < nfds; i++) {
		struct __k_pollfd *pfd = &fds[i];
		pfd->revents = 0;
		if (pfd->fd < 0)
			continue;
		struct file *f = fd_get(pfd->fd);
		if (!f) {
			pfd->revents = POLLNVAL;
		} else {
			int mask = f->fops && f->fops->poll ? f->fops->poll(f) :
			    POLLIN | POLLOUT;
			if (mask & POLLIN)
				mask |= POLLRDNORM;
			if (mask & POLLOUT)
				mask |= POLLWRNORM;
			pfd->revents = mask & (pfd->events | POLLERR | POLLHUP);
		}
		if (pfd->revents)
			ready++;
	}
	return ready;
}

/*
 * Readiness is tested with interrupts disabled and the sleep begins
 * before they are enabled again, so an interrupt-driven event (a key
 * press) cannot slip in between the test and the sleep.
 */
long sys_poll(struct __k_pollfd *ufds, unsigned nfds, int timeout_ms)
{
	struct __k_pollfd *fds;
	uint64_t deadline = 0;
	long ret;

	if (nfds > OPEN_MAX * 4)
		return -EINVAL;
	fds = kmalloc(nfds ? nfds * sizeof(*fds) : 1);
	if (!fds)
		return -ENOMEM;
	if (copy_from_user(fds, ufds, nfds * sizeof(*fds))) {
		kfree(fds);
		return -EFAULT;
	}
	if (timeout_ms > 0)
		deadline = ticks + ((uint64_t)timeout_ms * HZ + 999) / 1000 + 1;

	for (;;) {
		uint32_t flags = irq_save();
		ret = scan(fds, nfds);
		if (ret || timeout_ms == 0 || (deadline && ticks >= deadline)) {
			irq_restore(flags);
			break;
		}
		int err = sleep_on_deadline(&poll_chan, true, deadline);
		irq_restore(flags);
		if (err) {
			ret = -ERESTARTNOHAND;
			break;
		}
	}

	if (ret >= 0 && copy_to_user(ufds, fds, nfds * sizeof(*fds)))
		ret = -EFAULT;
	kfree(fds);
	return ret;
}
