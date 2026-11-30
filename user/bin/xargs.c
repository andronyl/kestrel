/* SPDX-License-Identifier: BSD-2-Clause */
/* xargs - construct argument lists and invoke a utility */
#include <ctype.h>
#include <err.h>
#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#define ARG_BYTES	(64 * 1024)

static bool trace;
static int status;

static void run(char **argv)
{
	int st;

	if (trace) {
		for (char **a = argv; *a; a++)
			fprintf(stderr, "%s%s", a == argv ? "" : " ", *a);
		fputc('\n', stderr);
	}
	pid_t pid = fork();
	if (pid == 0) {
		execvp(argv[0], argv);
		warn("%s", argv[0]);
		_exit(errno == ENOENT ? 127 : 126);
	}
	if (pid < 0)
		err(1, "fork");
	while (waitpid(pid, &st, 0) < 0 && errno == EINTR)
		;
	if (WIFEXITED(st) && WEXITSTATUS(st) == 255)
		errx(124, "%s: exited with status 255; aborting", argv[0]);
	if (WIFSIGNALED(st))
		errx(125, "%s: terminated by signal %d", argv[0], WTERMSIG(st));
	if (WIFEXITED(st) && WEXITSTATUS(st) >= 126)
		exit(WEXITSTATUS(st));
	if (!WIFEXITED(st) || WEXITSTATUS(st))
		status = 123;
}

/*
 * Read the next argument: blank-separated, with '...', "..." and
 * backslash quoting.  With -I, a whole line is one argument.
 */
static char *next_arg(bool whole_line)
{
	static char buf[ARG_BYTES];
	size_t n = 0;
	int c, quote = 0;

	do
		c = getchar();
	while (!whole_line && c != EOF && isspace(c));
	while (whole_line && (c == ' ' || c == '\t'))
		c = getchar();
	if (c == EOF)
		return NULL;

	for (; c != EOF; c = getchar()) {
		if (quote) {
			if (c == quote)
				quote = 0;
			else if (n < sizeof(buf) - 1)
				buf[n++] = c;
			continue;
		}
		if (whole_line ? c == '\n' : isspace(c))
			break;
		if (!whole_line && (c == '"' || c == '\'')) {
			quote = c;
			continue;
		}
		if (c == '\\') {
			c = getchar();
			if (c == EOF)
				break;
		}
		if (n < sizeof(buf) - 1)
			buf[n++] = c;
	}
	if (quote)
		errx(1, "unterminated quote");
	buf[n] = '\0';
	return strdup(buf);
}

int main(int argc, char **argv)
{
	int max_args = 0, c;
	const char *replace = NULL;
	char *default_cmd[] = { "echo", NULL };

	while ((c = getopt(argc, argv, "+n:I:tL:s:x")) != -1) {
		switch (c) {
		case 'n':
			max_args = atoi(optarg);
			break;
		case 'L':
			max_args = atoi(optarg);
			break;
		case 'I':
			replace = optarg;
			break;
		case 't':
			trace = true;
			break;
		case 's':
		case 'x':
			break;
		default:
			fprintf(stderr, "usage: xargs [-t] [-n number] "
			    "[-I replstr] [utility [argument...]]\n");
			return 1;
		}
	}
	char **cmd = optind < argc ? argv + optind : default_cmd;
	int ncmd = optind < argc ? argc - optind : 1;

	if (replace) {
		char *line;
		while ((line = next_arg(true))) {
			char **v = calloc(ncmd + 1, sizeof(char *));
			if (!v)
				err(1, NULL);
			for (int i = 0; i < ncmd; i++) {
				const char *at = strstr(cmd[i], replace);
				if (!at) {
					v[i] = cmd[i];
					continue;
				}
				size_t rl = strlen(replace);
				v[i] = malloc(strlen(cmd[i]) + strlen(line) + 1);
				if (!v[i])
					err(1, NULL);
				sprintf(v[i], "%.*s%s%s", (int)(at - cmd[i]),
				    cmd[i], line, at + rl);
			}
			run(v);
			free(line);
			free(v);
		}
		return status;
	}

	int cap = ncmd + 256;
	char **v = calloc(cap + 1, sizeof(char *));
	if (!v)
		err(1, NULL);
	bool any = false;
	for (;;) {
		int n = ncmd;
		size_t bytes = 0;
		char *a;
		memcpy(v, cmd, ncmd * sizeof(char *));
		while ((!max_args || n - ncmd < max_args) && n < cap &&
		    bytes < ARG_BYTES && (a = next_arg(false))) {
			v[n++] = a;
			bytes += strlen(a) + 1;
		}
		v[n] = NULL;
		if (n == ncmd && any)
			break;
		any = true;
		run(v);
		for (int i = ncmd; i < n; i++)
			free(v[i]);
		if (n == ncmd)
			break;
	}
	return status;
}
