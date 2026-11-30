/* SPDX-License-Identifier: BSD-2-Clause */
/* Running syntax trees (XCU 2.9). */
#include <errno.h>
#include <fcntl.h>
#include <fnmatch.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "sh.h"

int last_status;
pid_t last_bg_pid;
int loop_depth;
int break_count;
int continue_count;
bool returning;
int func_depth;
bool in_subshell;
int cond_depth;		/* >0 while running a condition: no errexit */

static bool interrupted(void)
{
	return break_count || continue_count || returning ||
	    (got_sigint && opt_interactive);
}

static void xtrace(char **argv)
{
	char *ps4 = expand_word(var_get("PS4") ? var_get("PS4") : "+ ", 0);

	fputs(ps4, stderr);
	free(ps4);
	for (char **a = argv; *a; a++)
		fprintf(stderr, "%s%s", a == argv ? "" : " ", *a);
	fputc('\n', stderr);
}

static void check_errexit(int status)
{
	if (opt_errexit && status != 0 && cond_depth == 0)
		sh_exit(status);
}

/* ------------------------------------------------------- redirections */

static bool save_fd(struct fdsave *save, int fd)
{
	if (!save)
		return true;
	for (int i = 0; i < save->n; i++)
		if (save->e[i].fd == fd)
			return true;
	if (save->n == FDSAVE_MAX) {
		sh_error("too many redirections");
		return false;
	}
	save->e[save->n].fd = fd;
	save->e[save->n].copy = fcntl(fd, F_DUPFD_CLOEXEC, 10);
	save->n++;
	return true;
}

void restore_redirs(struct fdsave *save)
{
	while (save->n > 0) {
		save->n--;
		int fd = save->e[save->n].fd, copy = save->e[save->n].copy;
		if (copy >= 0) {
			dup2(copy, fd);
			close(copy);
		} else {
			close(fd);
		}
	}
}

/* Write a here-document body to an unlinked temporary file. */
static int heredoc_fd(struct redir *r)
{
	char path[] = "/tmp/sh-heredocXXXXXX";
	char *body = r->quoted ? xstrdup(r->word) :
	    expand_word(r->word, EXP_HEREDOC);
	int fd = mkstemp(path);

	if (fd < 0) {
		sh_error("cannot create here-document: %s", strerror(errno));
		free(body);
		return -1;
	}
	unlink(path);
	size_t len = strlen(body);
	for (size_t off = 0; off < len;) {
		ssize_t n = write(fd, body + off, len - off);
		if (n < 0) {
			if (errno == EINTR)
				continue;
			break;
		}
		off += n;
	}
	free(body);
	lseek(fd, 0, SEEK_SET);
	return fd;
}

static int open_target(struct redir *r, const char *path)
{
	switch (r->type) {
	case R_IN:
		return open(path, O_RDONLY);
	case R_RDWR:
		return open(path, O_RDWR | O_CREAT, 0666);
	case R_APPEND:
		return open(path, O_WRONLY | O_CREAT | O_APPEND, 0666);
	case R_OUT:
		if (opt_noclobber) {
			struct stat st;
			if (stat(path, &st) == 0 && S_ISREG(st.st_mode)) {
				errno = EEXIST;
				return -1;
			}
		}
		/* fall through */
	case R_CLOBBER:
		return open(path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
	default:
		errno = EINVAL;
		return -1;
	}
}

bool apply_redirs(struct redir *r, struct fdsave *save)
{
	for (; r; r = r->next) {
		int fd;

		if (r->type == R_HEREDOC) {
			fd = heredoc_fd(r);
			if (fd < 0)
				return false;
		} else {
			char *word = expand_word(r->word, EXP_TILDE);
			if (expand_failed) {
				free(word);
				return false;
			}
			if (r->type == R_DUPIN || r->type == R_DUPOUT) {
				if (!save_fd(save, r->fd)) {
					free(word);
					return false;
				}
				if (strcmp(word, "-") == 0) {
					close(r->fd);
					free(word);
					continue;
				}
				char *end;
				long src = strtol(word, &end, 10);
				if (*end || end == word || src < 0 ||
				    fcntl(src, F_GETFD) < 0) {
					sh_error("%s: bad file descriptor", word);
					free(word);
					return false;
				}
				free(word);
				if (src != r->fd)
					dup2(src, r->fd);
				continue;
			}
			fd = open_target(r, word);
			if (fd < 0) {
				sh_error("%s: %s", word, strerror(errno));
				free(word);
				return false;
			}
			free(word);
		}

		if (fd == r->fd) {
			/* Opened straight onto the target; keep it across exec. */
			fcntl(fd, F_SETFD, 0);
			continue;
		}
		if (!save_fd(save, r->fd)) {
			close(fd);
			return false;
		}
		dup2(fd, r->fd);
		close(fd);
	}
	return true;
}

/* ------------------------------------------------------------ signals */

bool ignored_on_entry[NSIG];

/* Called once at startup, before the shell installs any handlers. */
void record_entry_signals(void)
{
	for (int sig = 1; sig < NSIG; sig++) {
		struct sigaction cur;
		if (sigaction(sig, NULL, &cur) == 0)
			ignored_on_entry[sig] = cur.sa_handler == SIG_IGN;
	}
}

/*
 * Give a child the signal dispositions it should see: whatever the shell
 * itself ignores or catches for its own purposes goes back to the
 * default, except signals that were ignored when the shell started or
 * that a trap ignores (XCU 2.11).
 */
void reset_child_signals(void)
{
	struct sigaction dfl = { .sa_handler = SIG_DFL };
	struct sigaction ign = { .sa_handler = SIG_IGN };

	for (int sig = 1; sig < NSIG; sig++) {
		if (sig == SIGKILL || sig == SIGSTOP)
			continue;
		bool keep_ignored = ignored_on_entry[sig] ||
		    (traps[sig] && !*traps[sig]);
		sigaction(sig, keep_ignored ? &ign : &dfl, NULL);
	}
	sigset_t none;
	sigemptyset(&none);
	sigprocmask(SIG_SETMASK, &none, NULL);
}

/* Set up a freshly forked child that will run (part of) a job. */
static void child_setup(pid_t pgid, bool foreground)
{
	in_subshell = true;
	if (job_control) {
		pid_t self = getpid();
		setpgid(self, pgid ? pgid : self);
		if (foreground)
			tcsetpgrp(0, pgid ? pgid : self);
	}
	job_control = false;
	opt_interactive = false;
	reset_child_signals();
	for (int sig = 1; sig < NSIG; sig++) {
		free(traps[sig]);
		traps[sig] = NULL;
	}
}

static pid_t fork_child(void)
{
	pid_t pid;

	fflush(NULL);
	pid = fork();
	if (pid < 0)
		sh_error("fork: %s", strerror(errno));
	return pid;
}

/* ----------------------------------------------------------- commands */

static _Noreturn void exec_external(char **argv)
{
	char **env = var_environ();
	const char *path;
	char buf[PATH_MAX];
	int err = ENOENT;

	if (strchr(argv[0], '/')) {
		execve(argv[0], argv, env);
		err = errno;
		path = argv[0];
	} else {
		const char *search = var_get("PATH");
		if (!search)
			search = "/bin:/sbin";
		path = NULL;
		for (const char *p = search;; p++) {
			const char *start = p;
			while (*p && *p != ':')
				p++;
			size_t dlen = p - start;
			if (dlen + strlen(argv[0]) + 2 <= sizeof(buf)) {
				if (dlen) {
					memcpy(buf, start, dlen);
					buf[dlen++] = '/';
				}
				strcpy(buf + dlen, argv[0]);
				execve(buf, argv, env);
				if (errno != ENOENT && errno != ENOTDIR) {
					err = errno;
					path = buf;
					if (err != EACCES)
						break;
				}
			}
			if (!*p)
				break;
		}
		if (!path) {
			sh_error("%s: not found", argv[0]);
			_exit(127);
		}
	}

	if (err == ENOEXEC) {
		/* Not a binary: run it as a shell script. */
		size_t argc = 0;
		while (argv[argc])
			argc++;
		char **nargv = xmalloc((argc + 2) * sizeof(char *));
		nargv[0] = "sh";
		nargv[1] = (char *)path;
		for (size_t i = 1; i <= argc; i++)
			nargv[i + 1] = argv[i];
		execve("/bin/sh", nargv, env);
		err = errno;
	}
	sh_error("%s: %s", argv[0], strerror(err));
	_exit(err == ENOENT ? 127 : 126);
}

static int call_function(struct node *body, char **argv, int argc)
{
	struct params saved = params_save();
	int status;

	params_set(argv + 1, argc - 1);
	func_depth++;
	status = exec_node(body, 0);
	func_depth--;
	if (returning) {
		returning = false;
		status = last_status;
	}
	params_restore(saved);
	return status;
}

/* Temporarily apply assignments; returns a list of NAME=old to restore. */
static char **assign_temporarily(char **assigns)
{
	int n = 0;
	char **old;

	for (char **a = assigns; a && *a; a++)
		n++;
	old = xmalloc((n + 1) * sizeof(char *));
	for (int i = 0; i < n; i++) {
		const char *eq = strchr(assigns[i], '=');
		size_t len = eq - assigns[i];
		char *name = xmalloc(len + 1);
		memcpy(name, assigns[i], len);
		name[len] = '\0';
		const char *val = var_get(name);
		if (val) {
			old[i] = xmalloc(len + strlen(val) + 2);
			sprintf(old[i], "%s=%s", name, val);
		} else {
			old[i] = name;
			name = NULL;
		}
		free(name);
		do_assignment(assigns[i], V_EXPORT);
	}
	old[n] = NULL;
	return old;
}

static void restore_assignments(char **old)
{
	for (char **o = old; *o; o++) {
		char *eq = strchr(*o, '=');
		if (eq) {
			*eq = '\0';
			var_set(*o, eq + 1, 0);
		} else {
			var_unset(*o);
		}
	}
	free_strv(old);
}

static int exec_simple(struct node *n, int flags)
{
	struct fdsave save = { 0 };
	char **argv;
	int argc = 0, status;
	bool special;

	unsigned subst_before = cmdsub_count;

	expand_failed = false;
	argv = expand_words(n->simple.words, EXP_FULL);
	if (expand_failed) {
		free_strv(argv);
		expand_failed = false;
		return 1;
	}
	while (argv[argc])
		argc++;

	if (argc == 0) {
		/*
		 * Assignments and redirections only.  The status is that of
		 * the last command substitution performed, or zero.
		 */
		status = 0;
		for (char **a = n->simple.assigns; a && *a; a++)
			if (!do_assignment(*a, 0))
				status = 1;
		if (status == 0 && cmdsub_count != subst_before)
			status = last_status;
		if (!apply_redirs(n->redirs, &save))
			status = 1;
		restore_redirs(&save);
		free_strv(argv);
		if (flags & X_NOFORK)
			sh_exit(status);
		return status;
	}

	if (opt_xtrace)
		xtrace(argv);

	builtin_fn builtin = find_builtin(argv[0], &special);
	struct node *func = builtin && special ? NULL : find_function(argv[0]);

	if (builtin && special) {
		for (char **a = n->simple.assigns; a && *a; a++)
			do_assignment(*a, 0);
		/* "exec" with only redirections makes them permanent. */
		bool permanent = strcmp(argv[0], "exec") == 0 && argc == 1;
		if (!apply_redirs(n->redirs, permanent ? NULL : &save)) {
			restore_redirs(&save);
			free_strv(argv);
			if (!opt_interactive)
				sh_exit(1);
			return 1;
		}
		status = builtin(argc, argv);
		fflush(stdout);
		restore_redirs(&save);
		free_strv(argv);
		return status;
	}

	if (func || builtin) {
		char **old = assign_temporarily(n->simple.assigns);
		if (apply_redirs(n->redirs, &save)) {
			status = func ? call_function(func, argv, argc) :
			    builtin(argc, argv);
			fflush(stdout);
		} else {
			status = 1;
		}
		restore_redirs(&save);
		restore_assignments(old);
		free_strv(argv);
		if (flags & X_NOFORK)
			sh_exit(status);
		return status;
	}

	/* An external command. */
	if (!(flags & X_NOFORK)) {
		pid_t pid = fork_child();
		if (pid < 0) {
			free_strv(argv);
			return 1;
		}
		if (pid > 0) {
			if (job_control)
				setpgid(pid, pid);
			free_strv(argv);
			return job_run_foreground(&pid, 1, job_control ? pid :
			    getpgrp(), n->text ? n->text : "");
		}
		child_setup(0, true);
	}
	for (char **a = n->simple.assigns; a && *a; a++)
		do_assignment(*a, V_EXPORT);
	if (!apply_redirs(n->redirs, NULL))
		_exit(1);
	exec_external(argv);
}

/* ---------------------------------------------------------- pipelines */

static int exec_pipeline(struct node *n, int flags)
{
	int count = n->pipe.n;
	pid_t *pids;
	pid_t pgid = 0;
	int prev = -1, status;

	if (count == 1) {
		/* "! command": no pipe, so no need to fork. */
		status = !exec_node(n->pipe.cmds[0], 0);
		if (flags & X_NOFORK)
			sh_exit(status);
		return status;
	}
	pids = xmalloc(count * sizeof(pid_t));

	for (int i = 0; i < count; i++) {
		int fds[2] = { -1, -1 };
		if (i < count - 1 && pipe(fds) < 0) {
			sh_error("pipe: %s", strerror(errno));
			break;
		}
		pid_t pid = fork_child();
		if (pid == 0) {
			child_setup(pgid, true);
			if (prev >= 0) {
				dup2(prev, 0);
				close(prev);
			}
			if (fds[1] >= 0) {
				close(fds[0]);
				dup2(fds[1], 1);
				close(fds[1]);
			}
			sh_exit(exec_node(n->pipe.cmds[i], X_NOFORK));
		}
		if (pid < 0) {
			count = i;
			break;
		}
		if (!pgid)
			pgid = pid;
		if (job_control)
			setpgid(pid, pgid);
		pids[i] = pid;
		if (prev >= 0)
			close(prev);
		if (fds[1] >= 0)
			close(fds[1]);
		prev = fds[0];
	}
	if (prev >= 0)
		close(prev);

	if (count == 0) {
		free(pids);
		return 1;
	}
	status = job_run_foreground(pids, count, job_control ? pgid : getpgrp(),
	    n->text ? n->text : "");
	free(pids);
	if (n->pipe.bang)
		status = !status;
	if (flags & X_NOFORK)
		sh_exit(status);
	return status;
}

static void exec_async(struct node *n)
{
	pid_t pid = fork_child();

	if (pid < 0)
		return;
	if (pid == 0) {
		bool had_job_control = job_control;
		child_setup(0, false);
		if (!had_job_control) {
			/* XCU 2.9.3.1: no job control means no keyboard. */
			signal(SIGINT, SIG_IGN);
			signal(SIGQUIT, SIG_IGN);
			int fd = open("/dev/null", O_RDONLY);
			if (fd > 0) {
				dup2(fd, 0);
				close(fd);
			}
		}
		sh_exit(exec_node(n, X_NOFORK));
	}
	if (job_control)
		setpgid(pid, pid);
	last_bg_pid = pid;
	job_add_background(&pid, 1, job_control ? pid : getpgrp(),
	    n->text ? n->text : "");
}

/* ---------------------------------------------------- compound commands */

static int exec_loop(struct node *n)
{
	bool until = n->type == N_UNTIL;
	int status = 0;

	loop_depth++;
	for (;;) {
		cond_depth++;
		int cond = exec_node(n->loop.cond, 0);
		cond_depth--;
		if (break_count || returning || (got_sigint && opt_interactive))
			break;
		if (continue_count) {
			if (--continue_count)
				break;
			continue;
		}
		if ((cond == 0) == until)
			break;
		status = exec_node(n->loop.body, 0);
		if (break_count) {
			break_count--;
			break;
		}
		if (continue_count) {
			if (--continue_count)
				break;
			continue;
		}
		if (returning || (got_sigint && opt_interactive))
			break;
	}
	loop_depth--;
	return status;
}

static int exec_for(struct node *n)
{
	char **words;
	int status = 0;

	if (n->for_.words) {
		words = expand_words(n->for_.words, EXP_FULL);
	} else {
		words = xmalloc((params.argc + 1) * sizeof(char *));
		for (int i = 0; i < params.argc; i++)
			words[i] = xstrdup(params.argv[i]);
		words[params.argc] = NULL;
	}

	loop_depth++;
	for (char **w = words; *w; w++) {
		if (!var_set(n->for_.var, *w, 0)) {
			status = 1;
			break;
		}
		status = exec_node(n->for_.body, 0);
		if (break_count) {
			break_count--;
			break;
		}
		if (continue_count) {
			if (--continue_count)
				break;
			continue;
		}
		if (returning || (got_sigint && opt_interactive))
			break;
	}
	loop_depth--;
	free_strv(words);
	return status;
}

static int exec_case(struct node *n)
{
	char *word = expand_word(n->case_.word, EXP_TILDE);

	for (struct case_item *it = n->case_.items; it; it = it->next) {
		for (char **p = it->patterns; *p; p++) {
			char *pat = expand_word(*p, EXP_TILDE | EXP_PATTERN);
			bool match = fnmatch(pat, word, 0) == 0;
			free(pat);
			if (match) {
				free(word);
				return it->body ? exec_node(it->body, 0) : 0;
			}
		}
	}
	free(word);
	return 0;
}

static int exec_compound(struct node *n, int flags)
{
	struct fdsave save = { 0 };
	int status;

	if (n->type == N_SUBSHELL && !(flags & X_NOFORK)) {
		pid_t pid = fork_child();
		if (pid < 0)
			return 1;
		if (pid == 0) {
			child_setup(0, true);
			sh_exit(exec_compound(n, X_NOFORK));
		}
		if (job_control)
			setpgid(pid, pid);
		return job_run_foreground(&pid, 1, job_control ? pid : getpgrp(),
		    n->text ? n->text : "");
	}

	if (!apply_redirs(n->redirs, (flags & X_NOFORK) ? NULL : &save)) {
		restore_redirs(&save);
		return 1;
	}
	switch (n->type) {
	case N_SUBSHELL:
	case N_BRACE:
		status = exec_node(n->body, 0);
		break;
	case N_IF:
		cond_depth++;
		status = exec_node(n->if_.cond, 0);
		cond_depth--;
		if (interrupted())
			break;
		if (status == 0)
			status = exec_node(n->if_.then, 0);
		else if (n->if_.els)
			status = exec_node(n->if_.els, 0);
		else
			status = 0;
		break;
	case N_WHILE:
	case N_UNTIL:
		status = exec_loop(n);
		break;
	case N_FOR:
		status = exec_for(n);
		break;
	case N_CASE:
		status = exec_case(n);
		break;
	default:
		status = 1;
		break;
	}
	restore_redirs(&save);
	if (flags & X_NOFORK)
		sh_exit(status);
	return status;
}

int exec_node(struct node *n, int flags)
{
	int status = 0;

	if (!n)
		return 0;

	switch (n->type) {
	case N_LIST:
		for (int i = 0; i < n->list.n; i++) {
			bool last = i == n->list.n - 1;
			if (n->list.async[i]) {
				exec_async(n->list.items[i]);
				status = 0;
			} else {
				status = exec_node(n->list.items[i],
				    last ? flags : 0);
			}
			last_status = status;
			run_traps();
			if (interrupted())
				break;
		}
		break;
	case N_AND:
	case N_OR:
		cond_depth++;
		status = exec_node(n->binary.left, 0);
		cond_depth--;
		last_status = status;
		if (!interrupted() && (status == 0) == (n->type == N_AND)) {
			status = exec_node(n->binary.right, flags);
			check_errexit(status);
		}
		break;
	case N_PIPELINE:
		if (n->pipe.bang)
			cond_depth++;
		status = exec_pipeline(n, flags);
		if (n->pipe.bang)
			cond_depth--;
		else
			check_errexit(status);
		break;
	case N_SIMPLE:
		status = exec_simple(n, flags);
		check_errexit(status);
		break;
	case N_FUNCDEF:
		define_function(n->func.name, n->func.body);
		status = 0;
		break;
	default:
		status = exec_compound(n, flags);
		check_errexit(status);
		break;
	}
	last_status = status;
	if (flags & X_NOFORK)
		sh_exit(status);
	return status;
}

/* Parse and run every command in src (for -c, eval, "." and traps). */
int exec_string(const char *src, const char *name)
{
	struct parser *p = parser_new(src);
	struct node *n;
	int status = 0;
	(void)name;

	for (;;) {
		enum parse_status st = parse_command(p, &n);
		if (st == PARSE_EOF)
			break;
		if (st == PARSE_INCOMPLETE) {
			sh_error("syntax error: unexpected end of file");
			status = 2;
			break;
		}
		if (st == PARSE_ERROR) {
			status = 2;
			break;
		}
		status = exec_node(n, 0);
		if (interrupted())
			break;
	}
	parser_free(p);
	last_status = status;
	return status;
}

_Noreturn void sh_exit(int status)
{
	static bool exiting;

	if (!exiting && traps[0] && !in_subshell) {
		exiting = true;
		char *action = traps[0];
		traps[0] = NULL;
		last_status = status;
		exec_string(action, "trap");
	}
	fflush(NULL);
	exit(status);
}
