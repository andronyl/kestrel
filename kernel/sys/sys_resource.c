/* SPDX-License-Identifier: BSD-2-Clause */
/* Resource limits, usage accounting and changing credentials. */
#include <proc.h>
#include <sys.h>

long sys_getrlimit(int resource, struct __k_rlimit *ulim)
{
	if (resource < 0 || resource >= RLIM_NLIMITS)
		return -EINVAL;
	return copy_to_user(ulim, &current->rlim[resource], sizeof(*ulim));
}

long sys_setrlimit(int resource, const struct __k_rlimit *ulim)
{
	struct __k_rlimit lim;

	if (resource < 0 || resource >= RLIM_NLIMITS)
		return -EINVAL;
	if (copy_from_user(&lim, ulim, sizeof(lim)))
		return -EFAULT;
	if (lim.rlim_cur > lim.rlim_max)
		return -EINVAL;
	if (lim.rlim_max > current->rlim[resource].rlim_max &&
	    current->cred.euid != 0)
		return -EPERM;
	if (resource == RLIMIT_NOFILE && lim.rlim_max > OPEN_MAX)
		return -EPERM;	/* the descriptor table is fixed in size */

	current->rlim[resource] = lim;
	if (resource == RLIMIT_STACK)
		current->as->stack_size = MIN(lim.rlim_cur, (uint64_t)USTACK_MAX);
	return 0;
}

static void ticks_to_timeval(uint32_t t, struct __k_timeval *tv)
{
	tv->tv_sec = t / HZ;
	tv->tv_usec = (t % HZ) * (1000000 / HZ);
	tv->__pad = 0;
}

long sys_getrusage(int who, struct __k_rusage *uru)
{
	struct __k_rusage ru;

	memset(&ru, 0, sizeof(ru));
	if (who == RUSAGE_SELF) {
		ticks_to_timeval(current->utime, &ru.ru_utime);
		ticks_to_timeval(current->stime, &ru.ru_stime);
	} else if (who == RUSAGE_CHILDREN) {
		ticks_to_timeval(current->cutime, &ru.ru_utime);
		ticks_to_timeval(current->cstime, &ru.ru_stime);
	} else {
		return -EINVAL;
	}
	return copy_to_user(uru, &ru, sizeof(ru));
}

/*
 * setreuid(): -1 leaves an id unchanged.  An unprivileged process may
 * set either id to its real or effective uid (and the effective uid also
 * to the saved one).  The saved uid follows the effective uid whenever
 * the real uid is set or the effective uid moves away from it.
 */
long sys_setreuid(uid_t ruid, uid_t euid)
{
	struct cred *c = &current->cred;
	bool root = c->euid == 0;

	if (ruid != (uid_t)-1 && !root && ruid != c->uid && ruid != c->euid)
		return -EPERM;
	if (euid != (uid_t)-1 && !root && euid != c->uid && euid != c->euid &&
	    euid != c->suid)
		return -EPERM;

	uid_t old_ruid = c->uid;
	if (ruid != (uid_t)-1)
		c->uid = ruid;
	if (euid != (uid_t)-1)
		c->euid = euid;
	if (ruid != (uid_t)-1 || (euid != (uid_t)-1 && euid != old_ruid))
		c->suid = c->euid;
	return 0;
}

long sys_setregid(gid_t rgid, gid_t egid)
{
	struct cred *c = &current->cred;
	bool root = c->euid == 0;

	if (rgid != (gid_t)-1 && !root && rgid != c->gid && rgid != c->egid)
		return -EPERM;
	if (egid != (gid_t)-1 && !root && egid != c->gid && egid != c->egid &&
	    egid != c->sgid)
		return -EPERM;

	gid_t old_rgid = c->gid;
	if (rgid != (gid_t)-1)
		c->gid = rgid;
	if (egid != (gid_t)-1)
		c->egid = egid;
	if (rgid != (gid_t)-1 || (egid != (gid_t)-1 && egid != old_rgid))
		c->sgid = c->egid;
	return 0;
}
