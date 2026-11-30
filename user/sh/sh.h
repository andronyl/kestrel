/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * A POSIX shell.  The pieces:
 *
 *   parse.c    tokens and the syntax tree
 *   expand.c   word expansion: parameters, commands, arithmetic, fields,
 *              pathnames
 *   arith.c    $(( )) evaluation
 *   exec.c     running trees: redirections, pipelines, compound commands
 *   builtin.c  built-in utilities
 *   jobs.c     job control
 *   var.c      variables and positional parameters
 *   main.c     startup and the read-eval loop
 */
#ifndef SH_H
#define SH_H

#include <stdbool.h>
#include <stddef.h>
#include <sys/types.h>

/* ---------------------------------------------------------------- tree */

enum redir_type {
	R_IN,		/* <  */
	R_OUT,		/* >  */
	R_CLOBBER,	/* >| */
	R_APPEND,	/* >> */
	R_RDWR,		/* <> */
	R_DUPIN,	/* <& */
	R_DUPOUT,	/* >& */
	R_HEREDOC,	/* << and <<- */
};

struct redir {
	struct redir	*next;
	enum redir_type	type;
	int		fd;
	char		*word;		/* target, or here-doc body */
	bool		quoted;		/* here-doc delimiter was quoted */
};

enum node_type {
	N_SIMPLE,
	N_PIPELINE,
	N_AND,
	N_OR,
	N_LIST,		/* sequence; each item may be asynchronous */
	N_SUBSHELL,
	N_BRACE,
	N_IF,
	N_WHILE,
	N_UNTIL,
	N_FOR,
	N_CASE,
	N_FUNCDEF,
};

struct case_item {
	struct case_item *next;
	char		**patterns;
	struct node	*body;
};

struct node {
	enum node_type	type;
	struct redir	*redirs;	/* for compound commands */
	union {
		struct {
			char	**assigns;
			char	**words;
		} simple;
		struct {
			struct node **cmds;
			int	n;
			bool	bang;
		} pipe;
		struct {
			struct node *left, *right;
		} binary;
		struct {
			struct node **items;
			bool	*async;
			int	n;
		} list;
		struct node	*body;		/* subshell, brace */
		struct {
			struct node *cond, *then, *els;
		} if_;
		struct {
			struct node *cond, *body;
		} loop;
		struct {
			char	*var;
			char	**words;	/* NULL: "$@" */
			struct node *body;
		} for_;
		struct {
			char	*word;
			struct case_item *items;
		} case_;
		struct {
			char	*name;
			struct node *body;
		} func;
	};
	char		*text;		/* source text, for job listings */
};

/* parse.c */
enum parse_status {
	PARSE_OK,
	PARSE_EOF,		/* nothing left */
	PARSE_INCOMPLETE,	/* input ended inside a construct */
	PARSE_ERROR,
};

struct parser;
struct parser *parser_new(const char *src);
void parser_free(struct parser *p);
enum parse_status parse_command(struct parser *p, struct node **out);
void parser_keep(struct parser *p);	/* tree must outlive the parser */
size_t parser_offset(struct parser *p);
size_t subst_length(const char *s, char close);

/* expand.c */
#define EXP_FIELDS	0x1	/* field splitting */
#define EXP_GLOB	0x2	/* pathname expansion */
#define EXP_TILDE	0x4
#define EXP_PATTERN	0x8	/* keep quoted pattern chars escaped */
#define EXP_HEREDOC	0x10	/* here-document body rules */
#define EXP_FULL	(EXP_FIELDS | EXP_GLOB | EXP_TILDE)

char **expand_words(char **words, int flags);
char *expand_word(const char *word, int flags);
void free_strv(char **v);
char *command_output(const char *cmd);
extern bool expand_failed;
extern unsigned cmdsub_count;

/* arith.c */
bool arith_eval(const char *expr, long *result);

/* exec.c */
#define X_NOFORK	0x1	/* already in a child: exec in place */
#define X_ASYNC		0x2

int exec_node(struct node *n, int flags);
int exec_string(const char *src, const char *name);
/* File descriptors displaced by redirections, for restoring afterwards. */
#define FDSAVE_MAX	16
struct fdsave {
	int	n;
	struct {
		int fd;
		int copy;	/* -1: fd was closed before */
	} e[FDSAVE_MAX];
};

bool apply_redirs(struct redir *r, struct fdsave *save);
void restore_redirs(struct fdsave *save);
void reset_child_signals(void);
void record_entry_signals(void);
extern bool ignored_on_entry[];
_Noreturn void sh_exit(int status);
void run_traps(void);
void trap_signal(int sig);
extern volatile int got_sigint;
extern int cond_depth;

extern int last_status;
extern pid_t last_bg_pid;
extern int loop_depth;
extern int break_count;		/* >0: break out of that many loops */
extern int continue_count;
extern bool returning;
extern int func_depth;
extern bool in_subshell;
extern pid_t shell_pid;	/* $$: unchanged in subshells */

/* builtin.c */
typedef int (*builtin_fn)(int argc, char **argv);
builtin_fn find_builtin(const char *name, bool *special);
struct node *find_function(const char *name);
void define_function(const char *name, struct node *body);
void set_trap(int sig, const char *action);
bool set_options(const char *arg);
bool in_dot(void);
char *read_script(const char *path);
int builtin_test(int argc, char **argv);
extern char *traps[];

/* jobs.c */
void jobs_init(bool interactive);
int job_run_foreground(pid_t *pids, int n, pid_t pgid, const char *text);
void job_add_background(pid_t *pids, int n, pid_t pgid, const char *text);
void jobs_notify(void);
int builtin_jobs(int argc, char **argv);
int builtin_fg(int argc, char **argv);
int builtin_bg(int argc, char **argv);
int builtin_wait(int argc, char **argv);
int builtin_kill(int argc, char **argv);
int wait_status(int status);
int signal_number(const char *s);
extern bool job_control;
extern pid_t shell_pgid;

/* var.c */
#define V_EXPORT	0x1
#define V_READONLY	0x2

void vars_init(char **envp);
const char *var_get(const char *name);
bool var_set(const char *name, const char *value, int flags);
bool var_unset(const char *name);
void var_set_flags(const char *name, int flags);
bool valid_name(const char *s, size_t len);
bool is_assignment(const char *word);
bool do_assignment(const char *word, int flags);
char **var_environ(void);
void var_print(int flag_filter, const char *prefix);

struct params {
	char	**argv;		/* $1 ... */
	int	argc;
};
extern struct params params;
extern char *arg0;
void params_set(char **argv, int argc);
struct params params_save(void);
void params_restore(struct params saved);

/* Options (set -o) */
extern bool opt_errexit, opt_xtrace, opt_noglob, opt_nounset, opt_noclobber;
extern bool opt_interactive, opt_verbose, opt_allexport, opt_notify;
const char *option_string(void);

/* util */
void *xmalloc(size_t n);
void *xrealloc(void *p, size_t n);
char *xstrdup(const char *s);
void sh_error(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

#endif
