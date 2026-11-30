/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * find - find files.
 *
 * Primaries: -name -path -type -perm -links -user -group -size -mtime
 * -newer -prune -depth -xdev -print -exec ... ; and -exec ... {} +,
 * combined with ! -a -o and parentheses.  Also -maxdepth/-mindepth.
 */
#include <dirent.h>
#include <err.h>
#include <errno.h>
#include <fnmatch.h>
#include <grp.h>
#include <limits.h>
#include <pwd.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

enum op { O_NAME, O_PATH, O_TYPE, O_PERM, O_LINKS, O_USER, O_GROUP,
	O_SIZE, O_MTIME, O_NEWER, O_PRUNE, O_PRINT, O_EXEC, O_TRUE, O_NOT,
	O_AND, O_OR };

struct expr {
	enum op		op;
	struct expr	*l, *r;
	const char	*s;
	long		n;
	int		cmp;		/* -1: less than, 0: exactly, 1: more */
	bool		perm_all;	/* -perm -mode */
	char		**argv;		/* -exec */
	bool		plus;		/* -exec ... {} + */
	char		**batch;
	int		nbatch;
};

static char **args;
static int nargs, ai;
static bool depth_first, xdev, need_print = true;
static int maxdepth = -1, mindepth;
static time_t now;
static int status;
static bool pruned;

static struct expr *parse_or(void);

static struct expr *node(enum op op)
{
	struct expr *e = calloc(1, sizeof(*e));

	if (!e)
		err(1, NULL);
	e->op = op;
	return e;
}

static const char *arg(const char *primary)
{
	if (ai >= nargs)
		errx(1, "%s: missing argument", primary);
	return args[ai++];
}

static void numeric(struct expr *e, const char *s)
{
	e->cmp = *s == '+' ? 1 : *s == '-' ? -1 : 0;
	if (*s == '+' || *s == '-')
		s++;
	char *end;
	e->n = strtol(s, &end, 10);
	if (*end && !(e->op == O_SIZE && *end == 'c' && !end[1]))
		errx(1, "invalid number '%s'", s);
	if (e->op == O_SIZE && *end == 'c')
		e->s = "c";
}

static struct expr *parse_primary(void)
{
	if (ai >= nargs)
		errx(1, "expression expected");
	const char *a = args[ai++];
	struct expr *e;

	if (strcmp(a, "(") == 0) {
		e = parse_or();
		if (ai >= nargs || strcmp(args[ai++], ")") != 0)
			errx(1, "missing ')'");
		return e;
	}
	if (strcmp(a, "!") == 0) {
		e = node(O_NOT);
		e->l = parse_primary();
		return e;
	}
	if (strcmp(a, "-name") == 0) {
		e = node(O_NAME);
		e->s = arg(a);
	} else if (strcmp(a, "-path") == 0) {
		e = node(O_PATH);
		e->s = arg(a);
	} else if (strcmp(a, "-type") == 0) {
		e = node(O_TYPE);
		e->s = arg(a);
		if (!strchr("bcdflps", e->s[0]) || e->s[1])
			errx(1, "-type: unknown type '%s'", e->s);
	} else if (strcmp(a, "-perm") == 0) {
		e = node(O_PERM);
		const char *m = arg(a);
		e->perm_all = *m == '-';
		e->n = strtol(m + e->perm_all, NULL, 8);
	} else if (strcmp(a, "-links") == 0) {
		e = node(O_LINKS);
		numeric(e, arg(a));
	} else if (strcmp(a, "-size") == 0) {
		e = node(O_SIZE);
		numeric(e, arg(a));
	} else if (strcmp(a, "-mtime") == 0) {
		e = node(O_MTIME);
		numeric(e, arg(a));
	} else if (strcmp(a, "-user") == 0) {
		e = node(O_USER);
		const char *u = arg(a);
		struct passwd *pw = getpwnam(u);
		e->n = pw ? (long)pw->pw_uid : strtol(u, NULL, 10);
	} else if (strcmp(a, "-group") == 0) {
		e = node(O_GROUP);
		const char *g = arg(a);
		struct group *gr = getgrnam(g);
		e->n = gr ? (long)gr->gr_gid : strtol(g, NULL, 10);
	} else if (strcmp(a, "-newer") == 0) {
		e = node(O_NEWER);
		struct stat st;
		const char *f = arg(a);
		if (stat(f, &st) < 0)
			err(1, "%s", f);
		e->n = st.st_mtime;
	} else if (strcmp(a, "-prune") == 0) {
		e = node(O_PRUNE);
	} else if (strcmp(a, "-print") == 0) {
		e = node(O_PRINT);
		need_print = false;
	} else if (strcmp(a, "-exec") == 0 || strcmp(a, "-ok") == 0) {
		e = node(O_EXEC);
		need_print = false;
		int start = ai;
		while (ai < nargs && strcmp(args[ai], ";") != 0 &&
		    !(strcmp(args[ai], "+") == 0 && ai > start &&
		    strcmp(args[ai - 1], "{}") == 0))
			ai++;
		if (ai >= nargs)
			errx(1, "-exec: missing ';' or '+'");
		e->plus = strcmp(args[ai], "+") == 0;
		e->argv = calloc(ai - start + 1, sizeof(char *));
		if (!e->argv)
			err(1, NULL);
		for (int i = start; i < ai; i++)
			e->argv[i - start] = args[i];
		e->n = ai - start;
		if (e->plus)
			e->n--;		/* drop the trailing {} */
		ai++;
	} else if (strcmp(a, "-depth") == 0) {
		depth_first = true;
		e = node(O_TRUE);
	} else if (strcmp(a, "-xdev") == 0 || strcmp(a, "-mount") == 0) {
		xdev = true;
		e = node(O_TRUE);
	} else if (strcmp(a, "-maxdepth") == 0) {
		maxdepth = atoi(arg(a));
		e = node(O_TRUE);
	} else if (strcmp(a, "-mindepth") == 0) {
		mindepth = atoi(arg(a));
		e = node(O_TRUE);
	} else {
		errx(1, "unknown primary '%s'", a);
	}
	return e;
}

static bool at_operand(void)
{
	return ai < nargs && strcmp(args[ai], ")") != 0 &&
	    strcmp(args[ai], "-o") != 0;
}

static struct expr *parse_and(void)
{
	struct expr *e = parse_primary();

	while (at_operand()) {
		if (strcmp(args[ai], "-a") == 0)
			ai++;
		struct expr *n = node(O_AND);
		n->l = e;
		n->r = parse_primary();
		e = n;
	}
	return e;
}

static struct expr *parse_or(void)
{
	struct expr *e = parse_and();

	while (ai < nargs && strcmp(args[ai], "-o") == 0) {
		ai++;
		struct expr *n = node(O_OR);
		n->l = e;
		n->r = parse_and();
		e = n;
	}
	return e;
}

static bool compare(long v, struct expr *e)
{
	return e->cmp > 0 ? v > e->n : e->cmp < 0 ? v < e->n : v == e->n;
}

static int run_command(char **argv)
{
	int st;
	pid_t pid;

	fflush(stdout);
	pid = fork();
	if (pid == 0) {
		execvp(argv[0], argv);
		warn("%s", argv[0]);
		_exit(127);
	}
	if (pid < 0) {
		warn("fork");
		return -1;
	}
	while (waitpid(pid, &st, 0) < 0 && errno == EINTR)
		;
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static void flush_batch(struct expr *e)
{
	if (!e->nbatch)
		return;
	char **argv = calloc(e->n + e->nbatch + 1, sizeof(char *));
	if (!argv)
		err(1, NULL);
	memcpy(argv, e->argv, e->n * sizeof(char *));
	memcpy(argv + e->n, e->batch, e->nbatch * sizeof(char *));
	if (run_command(argv) != 0)
		status = 1;
	for (int i = 0; i < e->nbatch; i++)
		free(e->batch[i]);
	e->nbatch = 0;
	free(argv);
}

static bool exec_primary(struct expr *e, const char *path)
{
	if (e->plus) {
		e->batch = realloc(e->batch, (e->nbatch + 1) * sizeof(char *));
		if (!e->batch || !(e->batch[e->nbatch] = strdup(path)))
			err(1, NULL);
		if (++e->nbatch >= 256)
			flush_batch(e);
		return true;
	}
	char **argv = calloc(e->n + 1, sizeof(char *));
	char **owned = calloc(e->n + 1, sizeof(char *));
	if (!argv || !owned)
		err(1, NULL);
	for (int i = 0; i < e->n; i++) {
		const char *a = e->argv[i];
		const char *brace = strstr(a, "{}");
		if (!brace) {
			argv[i] = (char *)a;
			continue;
		}
		/* Substitute every "{}" in the argument. */
		size_t len = strlen(a) + strlen(path) * 4 + 1;
		char *s = malloc(len);
		if (!s)
			err(1, NULL);
		s[0] = '\0';
		for (const char *p = a; *p;) {
			const char *b = strstr(p, "{}");
			if (!b) {
				strcat(s, p);
				break;
			}
			strncat(s, p, b - p);
			strcat(s, path);
			p = b + 2;
		}
		argv[i] = owned[i] = s;
	}
	bool ok = run_command(argv) == 0;
	for (int i = 0; i < e->n; i++)
		free(owned[i]);
	free(owned);
	free(argv);
	return ok;
}

static bool eval(struct expr *e, const char *path, const struct stat *st)
{
	const char *base;

	switch (e->op) {
	case O_NAME:
		base = strrchr(path, '/');
		base = base && base[1] ? base + 1 : path;
		return fnmatch(e->s, base, FNM_PERIOD) == 0 ||
		    (strcmp(base, ".") == 0 && fnmatch(e->s, base, 0) == 0);
	case O_PATH:
		return fnmatch(e->s, path, 0) == 0;
	case O_TYPE:
		switch (e->s[0]) {
		case 'b': return S_ISBLK(st->st_mode);
		case 'c': return S_ISCHR(st->st_mode);
		case 'd': return S_ISDIR(st->st_mode);
		case 'f': return S_ISREG(st->st_mode);
		case 'l': return S_ISLNK(st->st_mode);
		case 'p': return S_ISFIFO(st->st_mode);
		case 's': return S_ISSOCK(st->st_mode);
		}
		return false;
	case O_PERM:
		return e->perm_all ?
		    (st->st_mode & e->n) == (mode_t)e->n :
		    (st->st_mode & 07777) == (mode_t)e->n;
	case O_LINKS:
		return compare(st->st_nlink, e);
	case O_USER:
		return st->st_uid == (uid_t)e->n;
	case O_GROUP:
		return st->st_gid == (gid_t)e->n;
	case O_SIZE: {
		long size = e->s ? (long)st->st_size :
		    (long)((st->st_size + 511) / 512);
		return compare(size, e);
	}
	case O_MTIME:
		return compare((now - st->st_mtime) / 86400, e);
	case O_NEWER:
		return st->st_mtime > e->n;
	case O_PRUNE:
		pruned = true;
		return true;
	case O_PRINT:
		puts(path);
		return true;
	case O_EXEC:
		return exec_primary(e, path);
	case O_TRUE:
		return true;
	case O_NOT:
		return !eval(e->l, path, st);
	case O_AND:
		return eval(e->l, path, st) && eval(e->r, path, st);
	case O_OR:
		return eval(e->l, path, st) || eval(e->r, path, st);
	}
	return false;
}

static void visit(struct expr *e, const char *path, int depth, dev_t dev)
{
	struct stat st;

	if (lstat(path, &st) < 0) {
		warn("%s", path);
		status = 1;
		return;
	}
	if (xdev && depth > 0 && st.st_dev != dev)
		return;

	bool show = depth >= mindepth;
	pruned = false;
	if (!depth_first && show && (!e || eval(e, path, &st)) && need_print)
		puts(path);
	bool descend = !pruned && S_ISDIR(st.st_mode) &&
	    (maxdepth < 0 || depth < maxdepth);

	if (descend) {
		DIR *d = opendir(path);
		if (!d) {
			warn("%s", path);
			status = 1;
		} else {
			struct dirent *de;
			char child[PATH_MAX];
			while ((de = readdir(d))) {
				if (strcmp(de->d_name, ".") == 0 ||
				    strcmp(de->d_name, "..") == 0)
					continue;
				snprintf(child, sizeof(child), "%s%s%s", path,
				    path[strlen(path) - 1] == '/' ? "" : "/",
				    de->d_name);
				visit(e, child, depth + 1, depth ? dev : st.st_dev);
			}
			closedir(d);
		}
	}
	if (depth_first && show && (!e || eval(e, path, &st)) && need_print)
		puts(path);
}

static void flush_all(struct expr *e)
{
	if (!e)
		return;
	if (e->op == O_EXEC && e->plus)
		flush_batch(e);
	flush_all(e->l);
	flush_all(e->r);
}

int main(int argc, char **argv)
{
	int first_expr = 1;
	struct expr *e = NULL;

	while (first_expr < argc && argv[first_expr][0] != '-' &&
	    strcmp(argv[first_expr], "!") != 0 &&
	    strcmp(argv[first_expr], "(") != 0)
		first_expr++;

	args = argv + first_expr;
	nargs = argc - first_expr;
	now = time(NULL);
	if (nargs > 0) {
		e = parse_or();
		if (ai < nargs)
			errx(1, "unexpected '%s'", args[ai]);
	}

	if (first_expr == 1) {
		visit(e, ".", 0, 0);
	} else {
		for (int i = 1; i < first_expr; i++)
			visit(e, argv[i], 0, 0);
	}
	flush_all(e);
	return status;
}
