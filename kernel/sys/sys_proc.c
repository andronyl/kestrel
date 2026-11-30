/* SPDX-License-Identifier: BSD-2-Clause */
#include <proc.h>
#include <sys.h>
#include <vfs.h>

#include <abi/wait.h>

#define ARG_MAX		(128 * 1024)
#define ARGV_MAX	4096

long sys_exit(int status)
{
	proc_exit(__W_EXITCODE(status & 0xff, 0));
}

long sys_fork(void)
{
	return proc_fork();
}

static void free_strv(char **v)
{
	if (!v)
		return;
	for (char **p = v; *p; p++)
		kfree(*p);
	kfree(v);
}

/* Copy a user NULL-terminated string vector, charging it to *budget. */
static char **copy_strv(char *const *uv, size_t *budget, long *err)
{
	size_t n = 0;
	char **v;

	*err = 0;
	if (!uv)
		return kzalloc(sizeof(char *));

	for (;; n++) {
		char *s;
		if (n >= ARGV_MAX) {
			*err = -E2BIG;
			return NULL;
		}
		if (copy_from_user(&s, &uv[n], sizeof(s))) {
			*err = -EFAULT;
			return NULL;
		}
		if (!s)
			break;
	}

	v = kzalloc((n + 1) * sizeof(char *));
	if (!v) {
		*err = -ENOMEM;
		return NULL;
	}
	for (size_t i = 0; i < n; i++) {
		char *s = user_strdup(uv[i], *budget + 1);
		if (IS_ERR(s)) {
			*err = PTR_ERR(s) == -ENAMETOOLONG ? -E2BIG : PTR_ERR(s);
			free_strv(v);
			return NULL;
		}
		size_t len = strlen(s) + 1 + sizeof(char *);
		if (len > *budget) {
			kfree(s);
			free_strv(v);
			*err = -E2BIG;
			return NULL;
		}
		*budget -= len;
		v[i] = s;
	}
	return v;
}

long sys_execve(const char *upath, char *const *uargv, char *const *uenvp)
{
	size_t budget = ARG_MAX;
	char **argv = NULL, **envp = NULL;
	char *path;
	long err;

	path = user_strdup(upath, PATH_MAX);
	if (IS_ERR(path))
		return PTR_ERR(path);
	argv = copy_strv(uargv, &budget, &err);
	if (!argv)
		goto out;
	envp = copy_strv(uenvp, &budget, &err);
	if (!envp)
		goto out;
	err = do_execve(path, argv, envp);
out:
	free_strv(envp);
	free_strv(argv);
	kfree(path);
	return err;
}

long sys_waitpid(pid_t pid, int *ustatus, int options)
{
	int status = 0;
	pid_t ret;

	if (options & ~(WNOHANG | WUNTRACED | WCONTINUED))
		return -EINVAL;
	if (ustatus && uaccess_ok(ustatus, sizeof(int), true))
		return -EFAULT;
	ret = proc_wait(pid, &status, options, NULL);
	if (ret > 0 && ustatus)
		*ustatus = status;
	return ret;
}

long sys_getpid(void)
{
	return current->tgid;
}

long sys_getppid(void)
{
	return current->parent ? current->parent->pid : 0;
}

long sys_brk(uintptr_t addr)
{
	struct addrspace *as = current->as;

	if (addr && addr - as->heap_start <= rlimit_cur(current, RLIMIT_DATA))
		as_set_brk(as, addr);
	return current->as->brk;
}

long sys_getuid(void)  { return current->cred.uid; }
long sys_geteuid(void) { return current->cred.euid; }
long sys_getgid(void)  { return current->cred.gid; }
long sys_getegid(void) { return current->cred.egid; }

long sys_setuid(uid_t uid)
{
	struct cred *c = &current->cred;

	if (c->euid == 0)
		c->uid = c->euid = c->suid = uid;
	else if (uid == c->uid || uid == c->suid)
		c->euid = uid;
	else
		return -EPERM;
	return 0;
}

long sys_setgid(gid_t gid)
{
	struct cred *c = &current->cred;

	if (c->euid == 0)
		c->gid = c->egid = c->sgid = gid;
	else if (gid == c->gid || gid == c->sgid)
		c->egid = gid;
	else
		return -EPERM;
	return 0;
}

long sys_setpgid(pid_t pid, pid_t pgid)
{
	struct proc *p;

	if (pgid < 0)
		return -EINVAL;
	if (pid == 0)
		pid = current->tgid;
	if (pgid == 0)
		pgid = pid;

	p = proc_find(pid);
	if (!p || (p != current && p->parent != current))
		return -ESRCH;
	if (p->sid != current->sid)
		return -EPERM;
	if (p->sid == p->tgid)
		return -EPERM;	/* session leaders cannot move */
	if (pgid != pid) {
		bool found = false;
		for (struct proc *q = ptable; q < &ptable[NPROC]; q++) {
			if (q->state != P_UNUSED && q->state != P_ZOMBIE &&
			    q->pgid == pgid && q->sid == current->sid) {
				found = true;
				break;
			}
		}
		if (!found)
			return -EPERM;
	}
	p->pgid = pgid;
	proc_sync_group(p);
	return 0;
}

long sys_getpgid(pid_t pid)
{
	struct proc *p = pid ? proc_find(pid) : current;

	return p ? p->pgid : -ESRCH;
}

long sys_setsid(void)
{
	struct proc *p = current;

	/* A group leader would end up in a different session from its group. */
	for (struct proc *q = ptable; q < &ptable[NPROC]; q++)
		if (q->state != P_UNUSED && q->pgid == p->tgid)
			return -EPERM;
	p->sid = p->pgid = p->tgid;
	p->ctty = NULL;
	proc_sync_group(p);
	return p->sid;
}

long sys_getsid(pid_t pid)
{
	struct proc *p = pid ? proc_find(pid) : current;

	return p ? p->sid : -ESRCH;
}

long sys_sched_yield(void)
{
	yield();
	return 0;
}

long sys_times(struct __k_tms *ubuf)
{
	struct __k_tms t = {
		.tms_utime = current->utime,
		.tms_stime = current->stime,
		.tms_cutime = current->cutime,
		.tms_cstime = current->cstime,
	};

	if (ubuf && copy_to_user(ubuf, &t, sizeof(t)))
		return -EFAULT;
	return (long)(ticks & 0x7fffffff);
}

long sys_uname(struct __k_utsname *ubuf)
{
	struct __k_utsname u;

	memset(&u, 0, sizeof(u));
	strlcpy(u.sysname, KERNEL_NAME, sizeof(u.sysname));
	strlcpy(u.nodename, "kestrel", sizeof(u.nodename));
	strlcpy(u.release, KERNEL_RELEASE, sizeof(u.release));
	strlcpy(u.version, "#1", sizeof(u.version));
	strlcpy(u.machine, "i686", sizeof(u.machine));
	return copy_to_user(ubuf, &u, sizeof(u));
}
