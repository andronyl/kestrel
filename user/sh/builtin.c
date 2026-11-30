/* SPDX-License-Identifier: BSD-2-Clause */
/* Built-in utilities (XCU 2.14 special built-ins and friends). */
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/times.h>
#include <unistd.h>

#include "sh.h"

char *traps[NSIG];
static volatile sig_atomic_t trap_pending[NSIG];

struct function {
	struct function	*next;
	char		*name;
	struct node	*body;
};

static struct function *functions;

struct node *find_function(const char *name)
{
	for (struct function *f = functions; f; f = f->next)
		if (strcmp(f->name, name) == 0)
			return f->body;
	return NULL;
}

void define_function(const char *name, struct node *body)
{
	for (struct function *f = functions; f; f = f->next) {
		if (strcmp(f->name, name) == 0) {
			f->body = body;
			return;
		}
	}
	struct function *f = xmalloc(sizeof(*f));
	f->name = xstrdup(name);
	f->body = body;
	f->next = functions;
	functions = f;
}

static void undefine_function(const char *name)
{
	for (struct function **pp = &functions; *pp; pp = &(*pp)->next) {
		if (strcmp((*pp)->name, name) == 0) {
			struct function *f = *pp;
			*pp = f->next;
			free(f->name);
			free(f);
			return;
		}
	}
}

static int parse_count(const char *cmd, int argc, char **argv, int def)
{
	if (argc < 2)
		return def;
	char *end;
	long n = strtol(argv[1], &end, 10);
	if (*end || n < 0) {
		sh_error("%s: %s: numeric argument required", cmd, argv[1]);
		return -1;
	}
	return (int)n;
}

/* ---------------------------------------------------------- specials */

static int b_colon(int argc, char **argv)
{
	(void)argc, (void)argv;
	return 0;
}

static int b_false(int argc, char **argv)
{
	(void)argc, (void)argv;
	return 1;
}

static int b_break(int argc, char **argv)
{
	int n = parse_count("break", argc, argv, 1);

	if (n <= 0)
		return 1;
	if (loop_depth == 0)
		return 0;
	break_count = n > loop_depth ? loop_depth : n;
	return 0;
}

static int b_continue(int argc, char **argv)
{
	int n = parse_count("continue", argc, argv, 1);

	if (n <= 0)
		return 1;
	if (loop_depth == 0)
		return 0;
	continue_count = n > loop_depth ? loop_depth : n;
	return 0;
}

static int b_return(int argc, char **argv)
{
	int n = parse_count("return", argc, argv, last_status);

	if (n < 0)
		return 2;
	if (func_depth == 0 && !in_dot()) {
		sh_error("return: not in a function");
		return 1;
	}
	last_status = n & 0xff;
	returning = true;
	return last_status;
}

static int b_exit(int argc, char **argv)
{
	int n = parse_count("exit", argc, argv, last_status);

	sh_exit(n < 0 ? 2 : n & 0xff);
}

static char *read_file(const char *path)
{
	int fd = open(path, O_RDONLY | O_CLOEXEC);
	size_t len = 0, cap = 4096;
	char *buf;

	if (fd < 0)
		return NULL;
	buf = xmalloc(cap);
	for (;;) {
		if (len + 1 >= cap)
			buf = xrealloc(buf, cap *= 2);
		ssize_t n = read(fd, buf + len, cap - len - 1);
		if (n < 0 && errno == EINTR)
			continue;
		if (n <= 0)
			break;
		len += n;
	}
	close(fd);
	buf[len] = '\0';
	return buf;
}

char *read_script(const char *path)
{
	return read_file(path);
}

static int dot_depth;

bool in_dot(void)
{
	return dot_depth > 0;
}

static int b_dot(int argc, char **argv)
{
	char path[PATH_MAX];
	const char *file;
	char *src;
	int status;

	if (argc < 2) {
		sh_error(".: filename argument required");
		return 2;
	}
	file = argv[1];
	if (!strchr(file, '/')) {
		/* Search PATH for a readable file. */
		const char *search = var_get("PATH");
		file = NULL;
		for (const char *p = search ? search : ""; p && !file;) {
			const char *end = strchr(p, ':');
			size_t len = end ? (size_t)(end - p) : strlen(p);
			snprintf(path, sizeof(path), "%.*s%s%s", (int)len, p,
			    len ? "/" : "", argv[1]);
			if (access(path, R_OK) == 0)
				file = path;
			p = end ? end + 1 : NULL;
		}
		if (!file)
			file = argv[1];
	}
	src = read_file(file);
	if (!src) {
		sh_error(".: %s: %s", argv[1], strerror(errno));
		if (!opt_interactive)
			sh_exit(1);
		return 1;
	}
	dot_depth++;
	status = exec_string(src, argv[1]);
	dot_depth--;
	if (returning && func_depth == 0) {
		returning = false;
		status = last_status;
	}
	free(src);
	return status;
}

static int b_eval(int argc, char **argv)
{
	size_t len = 1;
	char *src;

	for (int i = 1; i < argc; i++)
		len += strlen(argv[i]) + 1;
	src = xmalloc(len);
	src[0] = '\0';
	for (int i = 1; i < argc; i++) {
		if (i > 1)
			strcat(src, " ");
		strcat(src, argv[i]);
	}
	int status = exec_string(src, "eval");
	free(src);
	return status;
}

static int b_exec(int argc, char **argv)
{
	char **env;

	if (argc < 2)
		return 0;
	reset_child_signals();
	env = var_environ();
	if (strchr(argv[1], '/')) {
		execve(argv[1], argv + 1, env);
	} else {
		/* Reuse execvp's PATH search with our environment. */
		extern char **environ;
		environ = env;
		execvp(argv[1], argv + 1);
	}
	sh_error("exec: %s: %s", argv[1], strerror(errno));
	if (!opt_interactive)
		sh_exit(errno == ENOENT ? 127 : 126);
	return errno == ENOENT ? 127 : 126;
}

static int export_or_readonly(int argc, char **argv, int flag)
{
	int status = 0;
	int i = 1;

	if (argc > 1 && strcmp(argv[1], "-p") == 0)
		i = 2;
	if (i >= argc) {
		var_print(flag, flag == V_EXPORT ? "export" : "readonly");
		return 0;
	}
	for (; i < argc; i++) {
		char *eq = strchr(argv[i], '=');
		size_t len = eq ? (size_t)(eq - argv[i]) : strlen(argv[i]);
		if (!valid_name(argv[i], len)) {
			sh_error("%s: %s: bad variable name", argv[0], argv[i]);
			status = 1;
			continue;
		}
		if (eq) {
			*eq = '\0';
			if (!var_set(argv[i], eq + 1, flag))
				status = 1;
			*eq = '=';
		} else {
			var_set_flags(argv[i], flag);
		}
	}
	return status;
}

static int b_export(int argc, char **argv)
{
	return export_or_readonly(argc, argv, V_EXPORT);
}

static int b_readonly(int argc, char **argv)
{
	return export_or_readonly(argc, argv, V_READONLY);
}

static bool *option_flag(char c)
{
	switch (c) {
	case 'a': return &opt_allexport;
	case 'b': return &opt_notify;
	case 'C': return &opt_noclobber;
	case 'e': return &opt_errexit;
	case 'f': return &opt_noglob;
	case 'u': return &opt_nounset;
	case 'v': return &opt_verbose;
	case 'x': return &opt_xtrace;
	default:  return NULL;
	}
}

static const struct {
	const char *name;
	char letter;
} long_options[] = {
	{ "allexport", 'a' }, { "notify", 'b' }, { "noclobber", 'C' },
	{ "errexit", 'e' }, { "noglob", 'f' }, { "nounset", 'u' },
	{ "verbose", 'v' }, { "xtrace", 'x' },
};

/* Apply "-abc" / "+abc"; returns false on an unknown option. */
bool set_options(const char *arg)
{
	bool on = arg[0] == '-';

	for (const char *c = arg + 1; *c; c++) {
		bool *flag = option_flag(*c);
		if (!flag) {
			sh_error("set: -%c: unknown option", *c);
			return false;
		}
		*flag = on;
	}
	return true;
}

static int b_set(int argc, char **argv)
{
	int i = 1;

	if (argc == 1) {
		var_print(0, NULL);
		return 0;
	}
	for (; i < argc; i++) {
		const char *a = argv[i];
		if (strcmp(a, "--") == 0) {
			i++;
			params_set(argv + i, argc - i);
			return 0;
		}
		if ((a[0] != '-' && a[0] != '+') || !a[1])
			break;
		if (a[1] == 'o') {
			bool on = a[0] == '-';
			if (i + 1 >= argc) {
				for (size_t k = 0; k < sizeof(long_options) /
				    sizeof(long_options[0]); k++)
					printf("%-12s %s\n", long_options[k].name,
					    *option_flag(long_options[k].letter) ?
					    "on" : "off");
				return 0;
			}
			const char *name = argv[++i];
			size_t k;
			for (k = 0; k < sizeof(long_options) /
			    sizeof(long_options[0]); k++)
				if (strcmp(long_options[k].name, name) == 0)
					break;
			if (k == sizeof(long_options) / sizeof(long_options[0])) {
				sh_error("set: %s: unknown option", name);
				return 1;
			}
			*option_flag(long_options[k].letter) = on;
			continue;
		}
		if (!set_options(a))
			return 1;
	}
	if (i < argc)
		params_set(argv + i, argc - i);
	return 0;
}

static int b_shift(int argc, char **argv)
{
	int n = parse_count("shift", argc, argv, 1);

	if (n < 0)
		return 1;
	if (n > params.argc) {
		sh_error("shift: can't shift that many");
		return 1;
	}
	params_set(params.argv + n, params.argc - n);
	return 0;
}

static int b_times(int argc, char **argv)
{
	struct tms t;
	long hz = sysconf(_SC_CLK_TCK);
	(void)argc, (void)argv;

	times(&t);
	printf("%ldm%ld.%02lds %ldm%ld.%02lds\n%ldm%ld.%02lds %ldm%ld.%02lds\n",
	    t.tms_utime / hz / 60, t.tms_utime / hz % 60, t.tms_utime % hz,
	    t.tms_stime / hz / 60, t.tms_stime / hz % 60, t.tms_stime % hz,
	    t.tms_cutime / hz / 60, t.tms_cutime / hz % 60, t.tms_cutime % hz,
	    t.tms_cstime / hz / 60, t.tms_cstime / hz % 60, t.tms_cstime % hz);
	return 0;
}

static void trap_handler(int sig)
{
	trap_pending[sig] = 1;
	if (sig == SIGINT)
		got_sigint = 1;
}

void set_trap(int sig, const char *action)
{
	struct sigaction sa = { 0 };

	free(traps[sig]);
	traps[sig] = action ? xstrdup(action) : NULL;
	if (sig == 0)
		return;
	if (!action)
		sa.sa_handler = (sig == SIGINT && opt_interactive) ?
		    trap_signal : SIG_DFL;
	else if (!*action)
		sa.sa_handler = SIG_IGN;
	else
		sa.sa_handler = trap_handler;
	sigaction(sig, &sa, NULL);
}

void run_traps(void)
{
	for (int sig = 1; sig < NSIG; sig++) {
		if (!trap_pending[sig])
			continue;
		trap_pending[sig] = 0;
		if (!traps[sig] || !*traps[sig])
			continue;
		int saved = last_status;
		exec_string(traps[sig], "trap");
		last_status = saved;
	}
}

static int b_trap(int argc, char **argv)
{
	int i = 1, status = 0;

	if (argc > 1 && strcmp(argv[1], "--") == 0)
		i++;
	if (i >= argc) {
		for (int sig = 0; sig < NSIG; sig++) {
			if (!traps[sig])
				continue;
			printf("trap -- '%s' %s\n", traps[sig],
			    sig ? strsignal(sig) : "EXIT");
		}
		return 0;
	}

	/* "trap N..." with a number first resets those signals. */
	const char *action = argv[i];
	bool reset = strcmp(action, "-") == 0 ||
	    (isdigit((unsigned char)action[0]) && signal_number(action) >= 0);
	if (!reset)
		i++;
	else if (strcmp(action, "-") == 0)
		i++;

	for (; i < argc; i++) {
		int sig = signal_number(argv[i]);
		if (sig < 0 || sig == SIGKILL || sig == SIGSTOP) {
			sh_error("trap: %s: bad signal", argv[i]);
			status = 1;
			continue;
		}
		set_trap(sig, reset ? NULL : action);
	}
	return status;
}

static int b_unset(int argc, char **argv)
{
	bool funcs = false;
	int i = 1, status = 0;

	if (argc > 1 && (strcmp(argv[1], "-f") == 0 ||
	    strcmp(argv[1], "-v") == 0)) {
		funcs = argv[1][1] == 'f';
		i = 2;
	}
	for (; i < argc; i++) {
		if (funcs)
			undefine_function(argv[i]);
		else if (!var_unset(argv[i]))
			status = 1;
	}
	return status;
}

/* ----------------------------------------------------------- regular */

static int b_cd(int argc, char **argv)
{
	const char *dir;
	char cwd[PATH_MAX];
	int i = 1;
	bool print = false;

	while (i < argc && (strcmp(argv[i], "-L") == 0 ||
	    strcmp(argv[i], "-P") == 0))
		i++;
	if (i < argc && strcmp(argv[i], "--") == 0)
		i++;

	if (i >= argc) {
		dir = var_get("HOME");
		if (!dir) {
			sh_error("cd: HOME not set");
			return 1;
		}
	} else if (strcmp(argv[i], "-") == 0) {
		dir = var_get("OLDPWD");
		if (!dir) {
			sh_error("cd: OLDPWD not set");
			return 1;
		}
		print = true;
	} else {
		dir = argv[i];
	}

	char *target = xstrdup(dir);
	if (chdir(target) < 0) {
		sh_error("cd: %s: %s", target, strerror(errno));
		free(target);
		return 1;
	}
	free(target);
	const char *old = var_get("PWD");
	if (old)
		var_set("OLDPWD", old, 0);
	if (getcwd(cwd, sizeof(cwd))) {
		var_set("PWD", cwd, V_EXPORT);
		if (print)
			printf("%s\n", cwd);
	}
	return 0;
}

static int b_pwd(int argc, char **argv)
{
	char cwd[PATH_MAX];
	(void)argc, (void)argv;

	if (!getcwd(cwd, sizeof(cwd))) {
		sh_error("pwd: %s", strerror(errno));
		return 1;
	}
	printf("%s\n", cwd);
	return 0;
}

/*
 * echo, XSI style: backslash escapes are interpreted and "\c" ends the
 * output.  A leading "-n" suppresses the newline, as /bin/echo does.
 */
static int b_echo(int argc, char **argv)
{
	int i = 1;
	bool newline = true;

	if (argc > 1 && strcmp(argv[1], "-n") == 0) {
		newline = false;
		i = 2;
	}
	for (; i < argc; i++) {
		for (const char *s = argv[i]; *s; s++) {
			if (*s != '\\' || !s[1]) {
				putchar(*s);
				continue;
			}
			switch (*++s) {
			case 'a': putchar('\a'); break;
			case 'b': putchar('\b'); break;
			case 'c': return ferror(stdout) ? 1 : 0;
			case 'f': putchar('\f'); break;
			case 'n': putchar('\n'); break;
			case 'r': putchar('\r'); break;
			case 't': putchar('\t'); break;
			case 'v': putchar('\v'); break;
			case '\\': putchar('\\'); break;
			case '0': {
				int v = 0;
				for (int k = 0; k < 3 && s[1] >= '0' && s[1] <= '7';
				    k++)
					v = v * 8 + (*++s - '0');
				putchar(v);
				break;
			}
			default:
				putchar('\\');
				putchar(*s);
				break;
			}
		}
		if (i + 1 < argc)
			putchar(' ');
	}
	if (newline)
		putchar('\n');
	return ferror(stdout) ? 1 : 0;
}

/* Read one line from fd 0 a byte at a time, so no input is consumed past
 * the newline (the rest belongs to whoever reads next). */
static int read_line(char **out, bool raw)
{
	size_t len = 0, cap = 128;
	char *buf = xmalloc(cap);
	int status = 0;

	for (;;) {
		char c;
		ssize_t n = read(0, &c, 1);
		if (n < 0 && errno == EINTR) {
			if (got_sigint) {
				status = 130;
				break;
			}
			continue;
		}
		if (n <= 0) {
			status = 1;
			break;
		}
		if (c == '\n')
			break;
		if (!raw && c == '\\') {
			n = read(0, &c, 1);
			if (n <= 0) {
				status = 1;
				break;
			}
			if (c == '\n')
				continue;	/* line continuation */
			if (len + 3 > cap)
				buf = xrealloc(buf, cap *= 2);
			buf[len++] = '\\';	/* keeps it quoted below */
		}
		if (len + 2 > cap)
			buf = xrealloc(buf, cap *= 2);
		buf[len++] = c;
	}
	buf[len] = '\0';
	*out = buf;
	return status;
}

static int b_read(int argc, char **argv)
{
	bool raw = false;
	int i = 1;
	char *line;
	int status;

	for (; i < argc && argv[i][0] == '-' && argv[i][1]; i++) {
		if (strcmp(argv[i], "--") == 0) {
			i++;
			break;
		}
		if (strcmp(argv[i], "-r") == 0) {
			raw = true;
		} else {
			sh_error("read: %s: unknown option", argv[i]);
			return 2;
		}
	}
	if (i >= argc) {
		sh_error("read: variable name required");
		return 2;
	}

	status = read_line(&line, raw);
	if (status == 130) {
		free(line);
		return status;
	}

	const char *ifs = var_get("IFS");
	if (!ifs)
		ifs = " \t\n";
	char *p = line;

	/* Leading IFS white space is dropped. */
	while (*p && strchr(ifs, *p) && isspace((unsigned char)*p))
		p++;

	for (; i < argc; i++) {
		bool last = i == argc - 1;
		char *field = xmalloc(strlen(p) + 1);
		size_t n = 0;

		while (*p) {
			if (!raw && *p == '\\' && p[1]) {
				field[n++] = p[1];
				p += 2;
				continue;
			}
			if (!last && strchr(ifs, *p))
				break;
			field[n++] = *p++;
		}
		/* The last variable gets the rest, minus trailing IFS space. */
		while (last && n && strchr(ifs, field[n - 1]) &&
		    isspace((unsigned char)field[n - 1]))
			n--;
		field[n] = '\0';
		if (!var_set(argv[i], field, 0))
			status = 2;
		free(field);

		/* Skip one delimiter plus surrounding IFS white space. */
		while (*p && strchr(ifs, *p) && isspace((unsigned char)*p))
			p++;
		if (*p && strchr(ifs, *p) && !isspace((unsigned char)*p))
			p++;
		while (*p && strchr(ifs, *p) && isspace((unsigned char)*p))
			p++;
	}
	free(line);
	return status;
}

static int b_umask(int argc, char **argv)
{
	mode_t mask;

	if (argc < 2) {
		mask = umask(0);
		umask(mask);
		printf("%04o\n", mask);
		return 0;
	}
	char *end;
	long m = strtol(argv[1], &end, 8);
	if (*end || m < 0 || m > 0777) {
		sh_error("umask: %s: invalid mode", argv[1]);
		return 1;
	}
	umask(m);
	return 0;
}

static bool is_special(const char *name);

static int b_command(int argc, char **argv)
{
	bool verbose = false, describe = false;
	int i = 1;

	for (; i < argc && argv[i][0] == '-'; i++) {
		if (strcmp(argv[i], "-v") == 0)
			describe = true;
		else if (strcmp(argv[i], "-V") == 0)
			describe = verbose = true;
		else if (strcmp(argv[i], "-p") == 0)
			;
		else
			break;
	}
	if (i >= argc)
		return 0;

	if (describe) {
		const char *name = argv[i];
		bool special;
		if (find_function(name)) {
			printf(verbose ? "%s is a function\n" : "%s\n", name);
			return 0;
		}
		if (find_builtin(name, &special)) {
			if (verbose)
				printf("%s is a %sshell builtin\n", name,
				    is_special(name) ? "special " : "");
			else
				printf("%s\n", name);
			return 0;
		}
		const char *path = var_get("PATH");
		char buf[PATH_MAX];
		for (const char *p = path ? path : ""; p;) {
			const char *end = strchr(p, ':');
			size_t len = end ? (size_t)(end - p) : strlen(p);
			snprintf(buf, sizeof(buf), "%.*s%s%s", (int)len, p,
			    len ? "/" : "", name);
			if (strchr(name, '/'))
				snprintf(buf, sizeof(buf), "%s", name);
			if (access(buf, X_OK) == 0) {
				printf(verbose ? "%s is %s\n" : "%s\n",
				    verbose ? name : buf, buf);
				return 0;
			}
			p = end ? end + 1 : NULL;
		}
		if (verbose)
			sh_error("%s: not found", name);
		return 1;
	}

	/* Run, bypassing functions. */
	bool special;
	builtin_fn b = find_builtin(argv[i], &special);
	if (b)
		return b(argc - i, argv + i);
	pid_t pid = fork();
	if (pid == 0) {
		reset_child_signals();
		char **env = var_environ();
		extern char **environ;
		environ = env;
		execvp(argv[i], argv + i);
		sh_error("%s: %s", argv[i], errno == ENOENT ? "not found" :
		    strerror(errno));
		_exit(errno == ENOENT ? 127 : 126);
	}
	if (pid < 0)
		return 1;
	return job_run_foreground(&pid, 1, getpgrp(), argv[i]);
}

static int b_type(int argc, char **argv)
{
	int status = 0;

	for (int i = 1; i < argc; i++) {
		char *v[] = { "command", "-V", argv[i], NULL };
		if (b_command(3, v))
			status = 1;
	}
	return status;
}

static int b_getopts(int argc, char **argv)
{
	static int nextchar;
	static int last_ind;

	if (argc < 3) {
		sh_error("getopts: usage: getopts optstring name [arg...]");
		return 2;
	}
	const char *optstring = argv[1];
	const char *name = argv[2];
	char **args = argc > 3 ? argv + 3 : params.argv;
	int nargs = argc > 3 ? argc - 3 : params.argc;
	bool quiet = optstring[0] == ':';
	const char *oi = var_get("OPTIND");
	int ind = oi ? atoi(oi) : 1;
	char buf[16];

	if (ind != last_ind || ind < 1)
		nextchar = 0;
	if (ind < 1)
		ind = 1;

	const char *arg = ind <= nargs ? args[ind - 1] : NULL;
	if (nextchar == 0) {
		if (!arg || arg[0] != '-' || !arg[1]) {
			var_set(name, "?", 0);
			return 1;
		}
		if (strcmp(arg, "--") == 0) {
			snprintf(buf, sizeof(buf), "%d", ind + 1);
			var_set("OPTIND", buf, 0);
			last_ind = ind + 1;
			var_set(name, "?", 0);
			return 1;
		}
		nextchar = 1;
	}

	char c = arg[nextchar++];
	const char *spec = c != ':' ? strchr(optstring, c) : NULL;
	bool end_of_word = arg[nextchar] == '\0';
	int status = 0;

	var_unset("OPTARG");
	if (!spec) {
		buf[0] = c;
		buf[1] = '\0';
		if (quiet)
			var_set("OPTARG", buf, 0);
		else
			sh_error("illegal option -- %c", c);
		var_set(name, "?", 0);
	} else if (spec[1] == ':') {
		if (!end_of_word) {
			var_set("OPTARG", arg + nextchar, 0);
		} else if (ind < nargs) {
			var_set("OPTARG", args[ind], 0);
			ind++;
		} else {
			buf[0] = c;
			buf[1] = '\0';
			if (quiet) {
				var_set("OPTARG", buf, 0);
				var_set(name, ":", 0);
			} else {
				sh_error("option requires an argument -- %c", c);
				var_set(name, "?", 0);
			}
			end_of_word = true;
			goto advance;
		}
		end_of_word = true;
		buf[0] = c;
		buf[1] = '\0';
		var_set(name, buf, 0);
	} else {
		buf[0] = c;
		buf[1] = '\0';
		var_set(name, buf, 0);
	}
advance:
	if (end_of_word) {
		ind++;
		nextchar = 0;
	}
	snprintf(buf, sizeof(buf), "%d", ind);
	var_set("OPTIND", buf, 0);
	last_ind = ind;
	return status;
}

/* ------------------------------------------------------------- table */

static const struct {
	const char	*name;
	builtin_fn	fn;
	bool		special;
} builtins[] = {
	{ ":",		b_colon,	true },
	{ ".",		b_dot,		true },
	{ "break",	b_break,	true },
	{ "continue",	b_continue,	true },
	{ "eval",	b_eval,		true },
	{ "exec",	b_exec,		true },
	{ "exit",	b_exit,		true },
	{ "export",	b_export,	true },
	{ "readonly",	b_readonly,	true },
	{ "return",	b_return,	true },
	{ "set",	b_set,		true },
	{ "shift",	b_shift,	true },
	{ "times",	b_times,	true },
	{ "trap",	b_trap,		true },
	{ "unset",	b_unset,	true },
	{ "bg",		builtin_bg,	false },
	{ "cd",		b_cd,		false },
	{ "command",	b_command,	false },
	{ "echo",	b_echo,		false },
	{ "false",	b_false,	false },
	{ "fg",		builtin_fg,	false },
	{ "getopts",	b_getopts,	false },
	{ "jobs",	builtin_jobs,	false },
	{ "kill",	builtin_kill,	false },
	{ "pwd",	b_pwd,		false },
	{ "read",	b_read,		false },
	{ "test",	builtin_test,	false },
	{ "[",		builtin_test,	false },
	{ "true",	b_colon,	false },
	{ "type",	b_type,		false },
	{ "umask",	b_umask,	false },
	{ "wait",	builtin_wait,	false },
};

static bool is_special(const char *name)
{
	for (size_t i = 0; i < sizeof(builtins) / sizeof(builtins[0]); i++)
		if (strcmp(builtins[i].name, name) == 0)
			return builtins[i].special;
	return false;
}

builtin_fn find_builtin(const char *name, bool *special)
{
	for (size_t i = 0; i < sizeof(builtins) / sizeof(builtins[0]); i++) {
		if (strcmp(builtins[i].name, name) == 0) {
			*special = builtins[i].special;
			return builtins[i].fn;
		}
	}
	*special = false;
	return NULL;
}
