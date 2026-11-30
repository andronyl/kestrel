/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * Job control (XCU 2.11).
 *
 * Every child the shell waits for belongs to a job in this table, so
 * that a single waitpid(-1) loop can account for whichever process it
 * reaps.  Foreground jobs only become visible to "jobs" if they stop.
 */
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

#include "sh.h"

enum job_state { JOB_RUNNING, JOB_STOPPED, JOB_DONE };

struct job {
	struct job	*next;
	int		id;		/* 0 until it is listed */
	pid_t		pgid;
	int		n;
	pid_t		*pids;
	int		*status;
	enum job_state	*state;
	char		*text;
	bool		notified;
};

bool job_control;
pid_t shell_pgid;

static struct job *jobs;
static struct job *current_job, *previous_job;
static struct termios shell_tmodes;
static bool have_tmodes;

int wait_status(int status)
{
	if (WIFEXITED(status))
		return WEXITSTATUS(status);
	if (WIFSIGNALED(status))
		return 128 + WTERMSIG(status);
	if (WIFSTOPPED(status))
		return 128 + WSTOPSIG(status);
	return 0;
}

void jobs_init(bool interactive)
{
	if (!interactive || !isatty(0))
		return;

	/* Wait until we are in the foreground before taking over. */
	for (;;) {
		pid_t fg = tcgetpgrp(0);
		if (fg < 0 || fg == getpgrp())
			break;
		kill(-getpgrp(), SIGTTIN);
	}

	signal(SIGTSTP, SIG_IGN);
	signal(SIGTTIN, SIG_IGN);
	signal(SIGTTOU, SIG_IGN);

	shell_pgid = getpid();
	if (getpgrp() != shell_pgid && setpgid(0, shell_pgid) < 0) {
		perror("sh: setpgid");
		return;
	}
	tcsetpgrp(0, shell_pgid);
	have_tmodes = tcgetattr(0, &shell_tmodes) == 0;
	job_control = true;
}

static enum job_state job_state(const struct job *j)
{
	bool stopped = false;

	for (int i = 0; i < j->n; i++) {
		if (j->state[i] == JOB_RUNNING)
			return JOB_RUNNING;
		if (j->state[i] == JOB_STOPPED)
			stopped = true;
	}
	return stopped ? JOB_STOPPED : JOB_DONE;
}

static int next_id(void)
{
	int id = 1;

	for (struct job *j = jobs; j; j = j->next)
		if (j->id >= id)
			id = j->id + 1;
	return id;
}

static struct job *job_new(pid_t *pids, int n, pid_t pgid, const char *text)
{
	struct job *j = xmalloc(sizeof(*j));

	memset(j, 0, sizeof(*j));
	j->pgid = pgid;
	j->n = n;
	j->pids = xmalloc(n * sizeof(pid_t));
	j->status = xmalloc(n * sizeof(int));
	j->state = xmalloc(n * sizeof(enum job_state));
	for (int i = 0; i < n; i++) {
		j->pids[i] = pids[i];
		j->status[i] = 0;
		j->state[i] = JOB_RUNNING;
	}
	j->text = xstrdup(text ? text : "");
	j->next = jobs;
	jobs = j;
	return j;
}

static void make_current(struct job *j)
{
	if (current_job != j) {
		previous_job = current_job;
		current_job = j;
	}
}

static void job_free(struct job *j)
{
	for (struct job **pp = &jobs; *pp; pp = &(*pp)->next) {
		if (*pp == j) {
			*pp = j->next;
			break;
		}
	}
	if (current_job == j) {
		current_job = previous_job;
		previous_job = NULL;
	}
	if (previous_job == j)
		previous_job = NULL;
	if (!current_job) {
		for (struct job *k = jobs; k; k = k->next)
			if (k->id)
				current_job = k;
	}
	free(j->pids);
	free(j->status);
	free(j->state);
	free(j->text);
	free(j);
}

/* Record a status change reported by waitpid(). */
static void update(pid_t pid, int status)
{
	for (struct job *j = jobs; j; j = j->next) {
		for (int i = 0; i < j->n; i++) {
			if (j->pids[i] != pid)
				continue;
			j->status[i] = status;
			if (WIFSTOPPED(status))
				j->state[i] = JOB_STOPPED;
			else if (WIFCONTINUED(status))
				j->state[i] = JOB_RUNNING;
			else
				j->state[i] = JOB_DONE;
			j->notified = false;
			return;
		}
	}
}

static bool reap(bool block)
{
	int status;
	int flags = block ? WUNTRACED : WNOHANG | WUNTRACED | WCONTINUED;
	pid_t pid = waitpid(-1, &status, flags);

	if (pid <= 0)
		return false;
	update(pid, status);
	return true;
}

static const char *state_name(const struct job *j)
{
	switch (job_state(j)) {
	case JOB_RUNNING:
		return "Running";
	case JOB_STOPPED:
		return "Stopped";
	default: {
		int st = j->status[j->n - 1];
		static char buf[64];
		if (WIFSIGNALED(st))
			return strsignal(WTERMSIG(st));
		if (WEXITSTATUS(st)) {
			snprintf(buf, sizeof(buf), "Done(%d)", WEXITSTATUS(st));
			return buf;
		}
		return "Done";
	}
	}
}

static void print_job(const struct job *j, bool show_pid)
{
	char mark = j == current_job ? '+' : j == previous_job ? '-' : ' ';

	if (show_pid)
		printf("[%d]%c %d %-24s %s\n", j->id, mark, (int)j->pgid,
		    state_name(j), j->text);
	else
		printf("[%d]%c  %-24s %s\n", j->id, mark, state_name(j),
		    j->text);
}

/* Wait until j is no longer running; returns its exit status. */
static int wait_fg(struct job *j)
{
	if (job_control)
		tcsetpgrp(0, j->pgid);

	while (job_state(j) == JOB_RUNNING) {
		if (!reap(true) && errno == ECHILD)
			break;
	}

	if (job_control) {
		tcsetpgrp(0, shell_pgid);
		if (have_tmodes)
			tcsetattr(0, TCSADRAIN, &shell_tmodes);
	}

	int last = j->status[j->n - 1];
	if (job_state(j) == JOB_STOPPED) {
		if (!j->id)
			j->id = next_id();
		make_current(j);
		putchar('\n');
		print_job(j, false);
		fflush(stdout);
		j->notified = true;
		for (int i = 0; i < j->n; i++)
			if (j->state[i] == JOB_STOPPED)
				last = j->status[i];
		return wait_status(last);
	}

	if (WIFSIGNALED(last) && opt_interactive) {
		int sig = WTERMSIG(last);
		if (sig == SIGINT)
			fputc('\n', stderr);
		else if (sig != SIGPIPE)
			fprintf(stderr, "%s%s\n", strsignal(sig),
			    (last & 0x80) ? " (core dumped)" : "");
	}
	job_free(j);
	return wait_status(last);
}

int job_run_foreground(pid_t *pids, int n, pid_t pgid, const char *text)
{
	return wait_fg(job_new(pids, n, pgid, text));
}

void job_add_background(pid_t *pids, int n, pid_t pgid, const char *text)
{
	struct job *j = job_new(pids, n, pgid, text);

	j->id = next_id();
	make_current(j);
	if (opt_interactive)
		fprintf(stderr, "[%d] %d\n", j->id, (int)pids[n - 1]);
}

/* Report finished background jobs, as done before each prompt. */
void jobs_notify(void)
{
	while (reap(false))
		;
	for (struct job *j = jobs, *next; j; j = next) {
		next = j->next;
		enum job_state st = job_state(j);
		if (st == JOB_DONE) {
			if (opt_interactive && j->id)
				print_job(j, false);
			job_free(j);
		} else if (st == JOB_STOPPED && !j->notified && j->id) {
			if (opt_interactive)
				print_job(j, false);
			j->notified = true;
		}
	}
	fflush(stdout);
}

/* Parse a job specification: %n, %+, %%, %-, %string, or a pid. */
static struct job *find_job(const char *spec)
{
	if (!spec || strcmp(spec, "%%") == 0 || strcmp(spec, "%+") == 0 ||
	    strcmp(spec, "%") == 0)
		return current_job;
	if (strcmp(spec, "%-") == 0)
		return previous_job;
	if (spec[0] == '%') {
		char *end;
		long id = strtol(spec + 1, &end, 10);
		for (struct job *j = jobs; j; j = j->next) {
			if (!j->id)
				continue;
			if (*end == '\0' && end != spec + 1 ? j->id == id :
			    strncmp(j->text, spec + 1, strlen(spec + 1)) == 0)
				return j;
		}
		return NULL;
	}
	pid_t pid = atoi(spec);
	for (struct job *j = jobs; j; j = j->next)
		for (int i = 0; i < j->n; i++)
			if (j->pids[i] == pid)
				return j;
	return NULL;
}

int builtin_jobs(int argc, char **argv)
{
	bool pids = argc > 1 && strcmp(argv[1], "-l") == 0;
	struct job *list[64];
	int n = 0;

	while (reap(false))
		;
	for (struct job *j = jobs; j && n < 64; j = j->next)
		if (j->id)
			list[n++] = j;
	/* The table is newest first; list oldest first. */
	while (n--) {
		print_job(list[n], pids);
		if (job_state(list[n]) == JOB_DONE)
			job_free(list[n]);
		else
			list[n]->notified = true;
	}
	return 0;
}

static void continue_job(struct job *j)
{
	for (int i = 0; i < j->n; i++)
		if (j->state[i] == JOB_STOPPED)
			j->state[i] = JOB_RUNNING;
	kill(-j->pgid, SIGCONT);
}

int builtin_fg(int argc, char **argv)
{
	struct job *j;

	if (!job_control) {
		sh_error("fg: no job control");
		return 1;
	}
	j = find_job(argc > 1 ? argv[1] : NULL);
	if (!j || !j->id) {
		sh_error("fg: no such job");
		return 1;
	}
	printf("%s\n", j->text);
	fflush(stdout);
	make_current(j);
	continue_job(j);
	return wait_fg(j);
}

int builtin_bg(int argc, char **argv)
{
	int ret = 0;

	if (!job_control) {
		sh_error("bg: no job control");
		return 1;
	}
	for (int i = argc > 1 ? 1 : 0; i < argc; i++) {
		struct job *j = find_job(argc > 1 ? argv[i] : NULL);
		if (!j || !j->id) {
			sh_error("bg: no such job");
			ret = 1;
			continue;
		}
		make_current(j);
		continue_job(j);
		printf("[%d] %s &\n", j->id, j->text);
		if (argc == 1)
			break;
	}
	return ret;
}

int builtin_wait(int argc, char **argv)
{
	int ret = 0;

	if (argc == 1) {
		for (;;) {
			bool running = false;
			for (struct job *j = jobs; j; j = j->next)
				if (job_state(j) == JOB_RUNNING)
					running = true;
			if (!running)
				break;
			if (!reap(true) && errno == ECHILD)
				break;
			if (got_sigint)
				return 130;
		}
		for (struct job *j = jobs, *next; j; j = next) {
			next = j->next;
			if (job_state(j) == JOB_DONE)
				job_free(j);
		}
		return 0;
	}

	for (int i = 1; i < argc; i++) {
		struct job *j = find_job(argv[i]);
		if (!j) {
			ret = 127;
			continue;
		}
		while (job_state(j) == JOB_RUNNING)
			if (!reap(true) && errno == ECHILD)
				break;
		ret = wait_status(j->status[j->n - 1]);
		if (job_state(j) == JOB_DONE)
			job_free(j);
	}
	return ret;
}

/* Signal number from a name ("INT", "SIGINT") or number; -1 if bad. */
int signal_number(const char *s)
{
	static const char *const names[] = {
		[SIGHUP] = "HUP", [SIGINT] = "INT", [SIGQUIT] = "QUIT",
		[SIGILL] = "ILL", [SIGTRAP] = "TRAP", [SIGABRT] = "ABRT",
		[SIGBUS] = "BUS", [SIGFPE] = "FPE", [SIGKILL] = "KILL",
		[SIGUSR1] = "USR1", [SIGSEGV] = "SEGV", [SIGUSR2] = "USR2",
		[SIGPIPE] = "PIPE", [SIGALRM] = "ALRM", [SIGTERM] = "TERM",
		[SIGCHLD] = "CHLD", [SIGCONT] = "CONT", [SIGSTOP] = "STOP",
		[SIGTSTP] = "TSTP", [SIGTTIN] = "TTIN", [SIGTTOU] = "TTOU",
		[SIGURG] = "URG", [SIGXCPU] = "XCPU", [SIGXFSZ] = "XFSZ",
		[SIGVTALRM] = "VTALRM", [SIGPROF] = "PROF",
		[SIGWINCH] = "WINCH", [SIGSYS] = "SYS",
	};

	if (*s >= '0' && *s <= '9') {
		int n = atoi(s);
		return n >= 0 && n < NSIG ? n : -1;
	}
	if (strncmp(s, "SIG", 3) == 0)
		s += 3;
	if (strcmp(s, "EXIT") == 0)
		return 0;
	for (int i = 1; i < NSIG; i++)
		if (names[i] && strcmp(names[i], s) == 0)
			return i;
	return -1;
}

int builtin_kill(int argc, char **argv)
{
	int sig = SIGTERM;
	int i = 1, ret = 0;

	if (argc > 1 && strcmp(argv[1], "-l") == 0) {
		if (argc > 2) {
			/* An exit status of a signalled process -> its name. */
			int n = atoi(argv[2]);
			if (n > 128)
				n -= 128;
			if (n <= 0 || n >= NSIG) {
				sh_error("kill: %s: invalid signal", argv[2]);
				return 1;
			}
			const char *list = "HUP INT QUIT ILL TRAP ABRT BUS FPE KILL "
			    "USR1 SEGV USR2 PIPE ALRM TERM STKFLT CHLD CONT STOP "
			    "TSTP TTIN TTOU URG XCPU XFSZ VTALRM PROF WINCH IO "
			    "PWR SYS";
			for (int k = 1; k < n; k++)
				list = strchr(list, ' ') + 1;
			printf("%.*s\n", (int)strcspn(list, " "), list);
			return 0;
		}
		printf("HUP INT QUIT ILL TRAP ABRT BUS FPE KILL USR1 SEGV USR2 "
		    "PIPE ALRM TERM CHLD CONT STOP TSTP TTIN TTOU URG XCPU "
		    "XFSZ VTALRM PROF WINCH SYS\n");
		return 0;
	}
	if (argc > 2 && strcmp(argv[1], "-s") == 0) {
		sig = signal_number(argv[2]);
		i = 3;
	} else if (argc > 1 && argv[1][0] == '-' && argv[1][1]) {
		sig = signal_number(argv[1] + 1);
		i = 2;
	}
	if (sig < 0) {
		sh_error("kill: invalid signal");
		return 1;
	}
	if (i >= argc) {
		sh_error("usage: kill [-s sig | -sig] pid | %%job ...");
		return 1;
	}
	for (; i < argc; i++) {
		pid_t target;
		if (argv[i][0] == '%') {
			struct job *j = find_job(argv[i]);
			if (!j) {
				sh_error("kill: %s: no such job", argv[i]);
				ret = 1;
				continue;
			}
			target = -j->pgid;
		} else {
			char *end;
			target = strtol(argv[i], &end, 10);
			if (*end || end == argv[i]) {
				sh_error("kill: %s: bad process id", argv[i]);
				ret = 1;
				continue;
			}
		}
		if (kill(target, sig) < 0) {
			sh_error("kill: %s: %s", argv[i], strerror(errno));
			ret = 1;
		}
	}
	return ret;
}
