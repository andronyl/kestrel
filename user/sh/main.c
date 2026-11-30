/* SPDX-License-Identifier: BSD-2-Clause */
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "sh.h"

volatile int got_sigint;
pid_t shell_pid;

void *xmalloc(size_t n)
{
	void *p = malloc(n ? n : 1);

	if (!p) {
		fputs("sh: out of memory\n", stderr);
		_exit(2);
	}
	return p;
}

void *xrealloc(void *p, size_t n)
{
	p = realloc(p, n ? n : 1);
	if (!p) {
		fputs("sh: out of memory\n", stderr);
		_exit(2);
	}
	return p;
}

char *xstrdup(const char *s)
{
	return strcpy(xmalloc(strlen(s) + 1), s);
}

void sh_error(const char *fmt, ...)
{
	va_list ap;

	fflush(stdout);
	fprintf(stderr, "%s: ", opt_interactive ? "sh" : arg0);
	va_start(ap, fmt);
	vfprintf(stderr, fmt, ap);
	va_end(ap);
	fputc('\n', stderr);
}

/* SIGINT in an interactive shell abandons the current input line. */
void trap_signal(int sig)
{
	(void)sig;
	got_sigint = 1;
}

static void usage(void)
{
	fputs("usage: sh [-eifluvx] [-o option] [-c string [name [arg...]] | "
	    "file [arg...]]\n", stderr);
	exit(2);
}

/*
 * Read one line from fd 0 without reading past it, so that commands run
 * from a script on standard input see the rest of it.  Returns false at
 * end of input.
 */
static bool read_input_line(char **buf, size_t *len, size_t *cap)
{
	bool any = false;

	for (;;) {
		char c;
		ssize_t n = read(0, &c, 1);
		if (n < 0) {
			if (errno == EINTR) {
				if (got_sigint)
					return false;
				continue;
			}
			return any;
		}
		if (n == 0)
			return any;
		any = true;
		if (*len + 2 > *cap)
			*buf = xrealloc(*buf, *cap = *cap * 2 + 128);
		(*buf)[(*len)++] = c;
		(*buf)[*len] = '\0';
		if (c == '\n')
			return true;
	}
}

static void prompt(const char *var)
{
	const char *ps = var_get(var);
	char *expanded;

	if (!ps)
		return;
	expanded = expand_word(ps, 0);
	expand_failed = false;
	fputs(expanded, stderr);
	fflush(stderr);
	free(expanded);
}

/*
 * The read-eval loop for standard input.  Lines accumulate in buf until
 * they form complete commands; each is run as soon as it is parsed.
 */
static _Noreturn void repl(void)
{
	char *buf = xmalloc(128);
	size_t len = 0, cap = 128;

	buf[0] = '\0';
	for (;;) {
		if (opt_interactive) {
			jobs_notify();
			prompt(len ? "PS2" : "PS1");
		}
		got_sigint = 0;
		if (!read_input_line(&buf, &len, &cap)) {
			if (got_sigint) {
				fputc('\n', stderr);
				len = 0;
				buf[0] = '\0';
				continue;
			}
			if (len) {
				/* Run whatever complete input remains. */
				struct parser *p = parser_new(buf);
				struct node *n;
				enum parse_status st;
				while ((st = parse_command(p, &n)) == PARSE_OK)
					exec_node(n, 0);
				if (st == PARSE_INCOMPLETE)
					sh_error("syntax error: unexpected end "
					    "of file");
				parser_free(p);
			}
			if (opt_interactive)
				fputs("exit\n", stderr);
			sh_exit(last_status);
		}
		if (opt_verbose)
			fputs(buf + (len - strlen(buf + 0)), stderr);

		struct parser *p = parser_new(buf);
		struct node *n;
		enum parse_status st;
		size_t consumed = 0;

		while ((st = parse_command(p, &n)) == PARSE_OK) {
			consumed = parser_offset(p);
			exec_node(n, 0);
			run_traps();
			if (got_sigint && opt_interactive)
				break;
		}
		parser_free(p);

		if (st == PARSE_INCOMPLETE && !got_sigint) {
			/* Keep the unparsed tail and read another line. */
			memmove(buf, buf + consumed, len - consumed + 1);
			len -= consumed;
			continue;
		}
		if (st == PARSE_ERROR) {
			last_status = 2;
			if (!opt_interactive)
				sh_exit(2);
		}
		len = 0;
		buf[0] = '\0';
	}
}

static void run_profile(const char *path)
{
	if (access(path, R_OK) != 0)
		return;
	char *src = read_script(path);
	if (src) {
		exec_string(src, path);
		free(src);
	}
}

int main(int argc, char **argv)
{
	const char *command = NULL;
	bool login = argv[0][0] == '-';
	bool force_interactive = false, from_stdin = false;
	int i;

	arg0 = argv[0];
	shell_pid = getpid();
	record_entry_signals();
	vars_init(environ);

	for (i = 1; i < argc; i++) {
		const char *a = argv[i];
		if ((a[0] != '-' && a[0] != '+') || !a[1])
			break;
		if (strcmp(a, "--") == 0) {
			i++;
			break;
		}
		if (strcmp(a, "-o") == 0 || strcmp(a, "+o") == 0) {
			if (++i >= argc)
				usage();
			char opt[3] = { a[0], 0, 0 };
			static const char *const names[] = {
				"allexport", "a", "noclobber", "C", "errexit",
				"e", "noglob", "f", "nounset", "u", "verbose",
				"v", "xtrace", "x", "notify", "b", NULL,
			};
			for (int k = 0; names[k]; k += 2)
				if (strcmp(names[k], argv[i]) == 0)
					opt[1] = names[k + 1][0];
			if (!opt[1] || !set_options(opt))
				usage();
			continue;
		}
		for (const char *c = a + 1; *c; c++) {
			char opt[3] = { a[0], *c, 0 };
			switch (*c) {
			case 'c':
				command = "";
				break;
			case 'i':
				force_interactive = true;
				break;
			case 'l':
				login = true;
				break;
			case 's':
				from_stdin = true;
				break;
			default:
				if (!set_options(opt))
					usage();
			}
		}
	}

	if (command) {
		if (i >= argc) {
			fputs("sh: -c requires an argument\n", stderr);
			exit(2);
		}
		command = argv[i++];
		if (i < argc)
			arg0 = argv[i++];
		params_set(argv + i, argc - i);
	} else if (i < argc && !from_stdin) {
		arg0 = argv[i++];
		params_set(argv + i, argc - i);
	} else {
		params_set(argv + i, argc - i);
	}

	opt_interactive = force_interactive || (!command &&
	    (from_stdin || arg0 == argv[0]) && isatty(0) && isatty(2));

	if (opt_interactive) {
		struct sigaction sa = { .sa_handler = trap_signal };
		sigaction(SIGINT, &sa, NULL);	/* no SA_RESTART */
		signal(SIGQUIT, SIG_IGN);
		signal(SIGTERM, SIG_IGN);
		jobs_init(true);
	}

	if (login) {
		run_profile("/etc/profile");
		const char *home = var_get("HOME");
		if (home) {
			char path[4096];
			snprintf(path, sizeof(path), "%s/.profile", home);
			run_profile(path);
		}
	}
	if (opt_interactive && var_get("ENV")) {
		char *env = expand_word(var_get("ENV"), 0);
		run_profile(env);
		free(env);
	}

	if (command) {
		exec_string(command, "-c");
		sh_exit(last_status);
	}
	if (arg0 != argv[0] && !from_stdin) {
		char *src = read_script(arg0);
		if (!src) {
			fprintf(stderr, "sh: %s: %s\n", arg0, strerror(errno));
			exit(errno == ENOENT ? 127 : 126);
		}
		exec_string(src, arg0);
		sh_exit(last_status);
	}
	repl();
}
