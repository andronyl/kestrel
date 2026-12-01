/* SPDX-License-Identifier: BSD-2-Clause */
#include <errno.h>
#include <limits.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define DEFAULT_PATH	"/bin:/usr/bin:/sbin:/usr/sbin"

int execv(const char *path, char *const argv[])
{
	return execve(path, argv, environ);
}

/*
 * Search PATH as POSIX describes.  A file that exists but is not a valid
 * executable is run as a shell script.  PATH comes from the caller's
 * environment, not from envp, as posix_spawnp requires.
 */
int execvpe(const char *file, char *const argv[], char *const envp[])
{
	const char *path, *p;
	char buf[PATH_MAX];
	int saw_eacces = 0;

	if (!*file) {
		errno = ENOENT;
		return -1;
	}
	if (strchr(file, '/'))
		goto direct;

	path = getenv("PATH");
	if (!path)
		path = DEFAULT_PATH;

	for (p = path;; p++) {
		const char *start = p;
		while (*p && *p != ':')
			p++;
		size_t dlen = p - start;
		size_t flen = strlen(file);
		if (dlen + flen + 2 > sizeof(buf)) {
			errno = ENAMETOOLONG;
		} else {
			/* An empty element means the current directory. */
			if (dlen) {
				memcpy(buf, start, dlen);
				buf[dlen++] = '/';
			}
			memcpy(buf + dlen, file, flen + 1);
			execve(buf, argv, envp);
			if (errno == ENOEXEC) {
				file = buf;
				goto script;
			}
			if (errno == EACCES)
				saw_eacces = 1;
			else if (errno != ENOENT && errno != ENOTDIR)
				return -1;
		}
		if (!*p)
			break;
	}
	if (saw_eacces)
		errno = EACCES;
	return -1;

direct:
	execve(file, argv, envp);
	if (errno != ENOEXEC)
		return -1;
script: {
	size_t argc = 0;
	while (argv[argc])
		argc++;
	char **nargv = malloc((argc + 2) * sizeof(char *));
	if (!nargv)
		return -1;
	nargv[0] = "sh";
	nargv[1] = (char *)file;
	for (size_t i = 1; i <= argc; i++)
		nargv[i + 1] = argv[i];
	execve("/bin/sh", nargv, envp);
	free(nargv);
	return -1;
	}
}

int execvp(const char *file, char *const argv[])
{
	return execvpe(file, argv, environ);
}

static char **collect(const char *arg0, va_list ap, char ***envp)
{
	va_list ap2;
	size_t n = 1;
	char **v;

	va_copy(ap2, ap);
	while (va_arg(ap2, char *))
		n++;
	va_end(ap2);

	v = malloc((n + 1) * sizeof(char *));
	if (!v)
		return NULL;
	v[0] = (char *)arg0;
	for (size_t i = 1; i <= n; i++)
		v[i] = va_arg(ap, char *);
	if (envp)
		*envp = va_arg(ap, char **);
	return v;
}

int execl(const char *path, const char *arg, ...)
{
	va_list ap;
	char **argv;

	va_start(ap, arg);
	argv = collect(arg, ap, NULL);
	va_end(ap);
	if (!argv)
		return -1;
	execv(path, argv);
	free(argv);
	return -1;
}

int execlp(const char *file, const char *arg, ...)
{
	va_list ap;
	char **argv;

	va_start(ap, arg);
	argv = collect(arg, ap, NULL);
	va_end(ap);
	if (!argv)
		return -1;
	execvp(file, argv);
	free(argv);
	return -1;
}

int execle(const char *path, const char *arg, ...)
{
	va_list ap;
	char **argv, **envp;

	va_start(ap, arg);
	argv = collect(arg, ap, &envp);
	va_end(ap);
	if (!argv)
		return -1;
	execve(path, argv, envp);
	free(argv);
	return -1;
}
