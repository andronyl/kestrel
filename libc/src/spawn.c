/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * posix_spawn, built on fork and exec.
 *
 * The child reports a failure before exec through a close-on-exec pipe:
 * if exec succeeds the parent reads end-of-file; otherwise it reads the
 * errno value, reaps the child and returns that error.
 */
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <spawn.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

enum { SA_OPEN, SA_CLOSE, SA_DUP2 };

struct __spawn_action {
	struct __spawn_action	*next;
	int			kind;
	int			fd;
	int			newfd;	/* dup2 target */
	int			oflag;
	mode_t			mode;
	char			path[];
};

int posix_spawn_file_actions_init(posix_spawn_file_actions_t *fa)
{
	fa->__head = fa->__tail = NULL;
	return 0;
}

int posix_spawn_file_actions_destroy(posix_spawn_file_actions_t *fa)
{
	struct __spawn_action *a, *next;

	for (a = fa->__head; a; a = next) {
		next = a->next;
		free(a);
	}
	fa->__head = fa->__tail = NULL;
	return 0;
}

static int add(posix_spawn_file_actions_t *fa, int kind, int fd, int newfd,
    const char *path, int oflag, mode_t mode)
{
	size_t len = path ? strlen(path) + 1 : 0;
	struct __spawn_action *a;

	if (fd < 0 || newfd < 0 || fd >= OPEN_MAX || newfd >= OPEN_MAX)
		return EBADF;
	if (!(a = malloc(sizeof(*a) + len)))
		return ENOMEM;
	a->next = NULL;
	a->kind = kind;
	a->fd = fd;
	a->newfd = newfd;
	a->oflag = oflag;
	a->mode = mode;
	if (path)
		memcpy(a->path, path, len);
	if (fa->__tail)
		fa->__tail->next = a;
	else
		fa->__head = a;
	fa->__tail = a;
	return 0;
}

int posix_spawn_file_actions_addopen(posix_spawn_file_actions_t *restrict fa,
    int fd, const char *restrict path, int oflag, mode_t mode)
{
	return add(fa, SA_OPEN, fd, 0, path, oflag, mode);
}

int posix_spawn_file_actions_addclose(posix_spawn_file_actions_t *fa, int fd)
{
	return add(fa, SA_CLOSE, fd, 0, NULL, 0, 0);
}

int posix_spawn_file_actions_adddup2(posix_spawn_file_actions_t *fa,
    int fd, int newfd)
{
	return add(fa, SA_DUP2, fd, newfd, NULL, 0, 0);
}

int posix_spawnattr_init(posix_spawnattr_t *attr)
{
	memset(attr, 0, sizeof(*attr));
	return 0;
}

int posix_spawnattr_destroy(posix_spawnattr_t *attr)
{
	(void)attr;
	return 0;
}

int posix_spawnattr_getflags(const posix_spawnattr_t *restrict attr,
    short *restrict flags)
{
	*flags = attr->__flags;
	return 0;
}

int posix_spawnattr_setflags(posix_spawnattr_t *attr, short flags)
{
	if (flags & ~(POSIX_SPAWN_RESETIDS | POSIX_SPAWN_SETPGROUP |
	    POSIX_SPAWN_SETSIGDEF | POSIX_SPAWN_SETSIGMASK |
	    POSIX_SPAWN_SETSCHEDPARAM | POSIX_SPAWN_SETSCHEDULER))
		return EINVAL;
	attr->__flags = flags;
	return 0;
}

int posix_spawnattr_getpgroup(const posix_spawnattr_t *restrict attr,
    pid_t *restrict pgroup)
{
	*pgroup = attr->__pgroup;
	return 0;
}

int posix_spawnattr_setpgroup(posix_spawnattr_t *attr, pid_t pgroup)
{
	attr->__pgroup = pgroup;
	return 0;
}

int posix_spawnattr_getsigdefault(const posix_spawnattr_t *restrict attr,
    sigset_t *restrict set)
{
	*set = attr->__sigdefault;
	return 0;
}

int posix_spawnattr_setsigdefault(posix_spawnattr_t *restrict attr,
    const sigset_t *restrict set)
{
	attr->__sigdefault = *set;
	return 0;
}

int posix_spawnattr_getsigmask(const posix_spawnattr_t *restrict attr,
    sigset_t *restrict set)
{
	*set = attr->__sigmask;
	return 0;
}

int posix_spawnattr_setsigmask(posix_spawnattr_t *restrict attr,
    const sigset_t *restrict set)
{
	attr->__sigmask = *set;
	return 0;
}

/* Runs in the child.  Returns only on failure, with errno set. */
static void child(int *errfd, const char *path, int search,
    const posix_spawn_file_actions_t *fa, const posix_spawnattr_t *attr,
    char *const argv[], char *const envp[], const sigset_t *oldmask)
{
	short flags = attr ? attr->__flags : 0;
	struct __spawn_action *a;
	sigset_t mask = *oldmask;

	if (flags & POSIX_SPAWN_SETSIGDEF) {
		struct sigaction sa;

		memset(&sa, 0, sizeof(sa));
		sa.sa_handler = SIG_DFL;
		for (int sig = 1; sig < NSIG; sig++)
			if (sigismember(&attr->__sigdefault, sig) == 1 &&
			    sig != SIGKILL && sig != SIGSTOP)
				sigaction(sig, &sa, NULL);
	}
	if ((flags & POSIX_SPAWN_SETPGROUP) && setpgid(0, attr->__pgroup) < 0)
		return;
	if ((flags & POSIX_SPAWN_RESETIDS) &&
	    (setgid(getgid()) < 0 || setuid(getuid()) < 0))
		return;

	for (a = fa ? fa->__head : NULL; a; a = a->next) {
		int fd;

		/* Keep the error pipe out of the way of the actions. */
		if (a->fd == *errfd ||
		    (a->kind == SA_DUP2 && a->newfd == *errfd)) {
			int moved = fcntl(*errfd, F_DUPFD_CLOEXEC, 0);
			if (moved < 0)
				return;
			close(*errfd);
			*errfd = moved;
		}
		switch (a->kind) {
		case SA_OPEN:
			fd = open(a->path, a->oflag, a->mode);
			if (fd < 0)
				return;
			if (fd != a->fd) {
				if (dup2(fd, a->fd) < 0)
					return;
				close(fd);
			}
			break;
		case SA_CLOSE:
			/* Closing an already-closed descriptor is not an error. */
			close(a->fd);
			break;
		case SA_DUP2:
			if (a->fd == a->newfd) {
				/* POSIX: clear close-on-exec instead. */
				int fl = fcntl(a->fd, F_GETFD);
				if (fl < 0 || fcntl(a->fd, F_SETFD,
				    fl & ~FD_CLOEXEC) < 0)
					return;
			} else if (dup2(a->fd, a->newfd) < 0) {
				return;
			}
			break;
		}
	}

	if (flags & POSIX_SPAWN_SETSIGMASK)
		mask = attr->__sigmask;
	sigprocmask(SIG_SETMASK, &mask, NULL);

	if (search)
		execvpe(path, argv, envp);
	else
		execve(path, argv, envp);
}

static int spawn(pid_t *restrict pidp, const char *path, int search,
    const posix_spawn_file_actions_t *fa, const posix_spawnattr_t *attr,
    char *const argv[], char *const envp[])
{
	sigset_t all, old;
	int p[2], err = 0;
	pid_t pid;

	if (pipe(p) < 0)
		return errno;
	if (fcntl(p[0], F_SETFD, FD_CLOEXEC) < 0 ||
	    fcntl(p[1], F_SETFD, FD_CLOEXEC) < 0) {
		err = errno;
		close(p[0]);
		close(p[1]);
		return err;
	}

	/* No handler of ours may run in the child before exec. */
	sigfillset(&all);
	sigprocmask(SIG_BLOCK, &all, &old);
	pid = fork();
	if (pid == 0) {
		close(p[0]);
		child(&p[1], path, search, fa, attr, argv, envp, &old);
		err = errno;
		write(p[1], &err, sizeof(err));
		_exit(127);
	}
	if (pid < 0)
		err = errno;
	sigprocmask(SIG_SETMASK, &old, NULL);
	close(p[1]);

	if (pid > 0) {
		ssize_t n;

		while ((n = read(p[0], &err, sizeof(err))) < 0 &&
		    errno == EINTR)
			;
		if (n == (ssize_t)sizeof(err)) {
			while (waitpid(pid, NULL, 0) < 0 && errno == EINTR)
				;
		} else {
			err = 0;
			if (pidp)
				*pidp = pid;
		}
	}
	close(p[0]);
	return err;
}

int posix_spawn(pid_t *restrict pid, const char *restrict path,
    const posix_spawn_file_actions_t *fa,
    const posix_spawnattr_t *restrict attr,
    char *const argv[restrict], char *const envp[restrict])
{
	return spawn(pid, path, 0, fa, attr, argv, envp);
}

int posix_spawnp(pid_t *restrict pid, const char *restrict file,
    const posix_spawn_file_actions_t *fa,
    const posix_spawnattr_t *restrict attr,
    char *const argv[restrict], char *const envp[restrict])
{
	return spawn(pid, file, 1, fa, attr, argv, envp);
}
