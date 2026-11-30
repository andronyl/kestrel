/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * Word expansion (XCU 2.6): tilde, parameter, command and arithmetic
 * expansion, then field splitting, pathname expansion and quote removal.
 *
 * A word is scanned once.  Characters are accumulated into the current
 * field together with a flag saying whether they were quoted; quoted
 * characters are never split on and are literal in patterns.  Unquoted
 * expansion results are split on IFS as they are inserted, so field
 * boundaries can fall in the middle of a word as POSIX requires.
 */
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fnmatch.h>
#include <limits.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "sh.h"

bool expand_failed;
unsigned cmdsub_count;	/* command substitutions performed so far */

struct field {
	char	*s;
	char	*quoted;	/* parallel to s */
	size_t	len, cap;
	bool	nonempty;	/* contains a quoted empty string, e.g. "" */
	bool	globbable;	/* has an unquoted * ? or [ */
};

struct expansion {
	int		flags;
	struct field	cur;
	char		**out;
	int		nout, capout;
	bool		ws_split;	/* last split was on IFS white space */
};

/* ---------------------------------------------------------- utilities */

void free_strv(char **v)
{
	if (!v)
		return;
	for (char **p = v; *p; p++)
		free(*p);
	free(v);
}

static void add(struct expansion *e, char c, bool quoted)
{
	struct field *f = &e->cur;

	if (f->len + 2 > f->cap) {
		f->cap = f->cap ? f->cap * 2 : 64;
		f->s = xrealloc(f->s, f->cap);
		f->quoted = xrealloc(f->quoted, f->cap);
	}
	f->s[f->len] = c;
	f->quoted[f->len++] = quoted;
	if (!quoted && (c == '*' || c == '?' || c == '['))
		f->globbable = true;
}

static void push_out(struct expansion *e, char *s)
{
	if (e->nout + 2 > e->capout) {
		e->capout = e->capout ? e->capout * 2 : 8;
		e->out = xrealloc(e->out, e->capout * sizeof(char *));
	}
	e->out[e->nout++] = s;
	e->out[e->nout] = NULL;
}

/* Literal text of the field, quotes removed. */
static char *field_text(struct field *f)
{
	char *s = xmalloc(f->len + 1);

	memcpy(s, f->s, f->len);
	s[f->len] = '\0';
	return s;
}

/* The field as an fnmatch() pattern: quoted metacharacters escaped. */
static char *field_pattern(struct field *f)
{
	char *s = xmalloc(f->len * 2 + 1);
	size_t n = 0;

	for (size_t i = 0; i < f->len; i++) {
		char c = f->s[i];
		if (f->quoted[i] && strchr("*?[]\\", c))
			s[n++] = '\\';
		else if (!f->quoted[i] && c == '\\')
			s[n++] = '\\';
		s[n++] = c;
	}
	s[n] = '\0';
	return s;
}

static int compare_str(const void *a, const void *b)
{
	return strcoll(*(char *const *)a, *(char *const *)b);
}

/* ----------------------------------------------------- pathname expansion */

static bool has_magic(const char *pat, size_t len)
{
	for (size_t i = 0; i < len; i++) {
		if (pat[i] == '\\' && i + 1 < len)
			i++;
		else if (pat[i] == '*' || pat[i] == '?' || pat[i] == '[')
			return true;
	}
	return false;
}

/* Remove backslash escapes from a pattern component. */
static void unescape(char *dst, const char *src, size_t len)
{
	size_t n = 0;

	for (size_t i = 0; i < len; i++) {
		if (src[i] == '\\' && i + 1 < len)
			i++;
		dst[n++] = src[i];
	}
	dst[n] = '\0';
}

static void glob_dir(struct expansion *e, const char *base, const char *pat,
    int *found)
{
	while (*pat == '/')
		pat++;
	const char *end = strchr(pat, '/');
	size_t clen = end ? (size_t)(end - pat) : strlen(pat);
	char comp[NAME_MAX * 2 + 2];
	char path[PATH_MAX];

	if (clen >= sizeof(comp))
		return;
	memcpy(comp, pat, clen);
	comp[clen] = '\0';

	if (!has_magic(comp, clen)) {
		char lit[NAME_MAX + 1];
		unescape(lit, comp, clen);
		snprintf(path, sizeof(path), "%s%s%s", base,
		    *base && base[strlen(base) - 1] != '/' ? "/" : "", lit);
		if (!end) {
			struct stat st;
			if (lstat(path, &st) == 0) {
				push_out(e, xstrdup(path));
				(*found)++;
			}
		} else {
			glob_dir(e, path, end, found);
		}
		return;
	}

	DIR *d = opendir(*base ? base : ".");
	struct dirent *ent;
	if (!d)
		return;
	int first = e->nout;
	while ((ent = readdir(d))) {
		if (fnmatch(comp, ent->d_name, FNM_PERIOD) != 0)
			continue;
		if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0)
			if (comp[0] != '.')
				continue;
		snprintf(path, sizeof(path), "%s%s%s", base,
		    *base && base[strlen(base) - 1] != '/' ? "/" : "",
		    ent->d_name);
		if (!end) {
			push_out(e, xstrdup(path));
			(*found)++;
		} else {
			struct stat st;
			if (stat(path, &st) == 0 && S_ISDIR(st.st_mode))
				glob_dir(e, path, end, found);
		}
	}
	closedir(d);
	qsort(e->out + first, e->nout - first, sizeof(char *), compare_str);
}

static void finish_field(struct expansion *e, bool force)
{
	struct field *f = &e->cur;

	if (f->len == 0 && !f->nonempty && !force)
		return;

	if ((e->flags & EXP_GLOB) && f->globbable && !opt_noglob) {
		char *pat = field_pattern(f);
		int found = 0;
		glob_dir(e, *pat == '/' ? "/" : "", pat, &found);
		free(pat);
		if (found)
			goto reset;
	}
	if (e->flags & EXP_PATTERN)
		push_out(e, field_pattern(f));
	else
		push_out(e, field_text(f));
reset:
	f->len = 0;
	f->nonempty = false;
	f->globbable = false;
}

/* -------------------------------------------------------- insertion */

static const char *ifs(void)
{
	const char *v = var_get("IFS");
	return v ? v : " \t\n";
}

static bool is_ifs_space(char c)
{
	return c == ' ' || c == '\t' || c == '\n';
}

/* Insert expansion output, splitting it into fields unless quoted. */
static void insert(struct expansion *e, const char *s, bool quoted)
{
	const char *sep = ifs();

	if (quoted || !(e->flags & EXP_FIELDS) || !*sep) {
		for (; *s; s++)
			add(e, *s, quoted);
		if (quoted)
			e->cur.nonempty = true;
		return;
	}
	for (; *s; s++) {
		if (!strchr(sep, *s)) {
			add(e, *s, false);
			e->ws_split = false;
			continue;
		}
		if (is_ifs_space(*s)) {
			if (e->cur.len || e->cur.nonempty) {
				finish_field(e, false);
				e->ws_split = true;
			}
		} else {
			/* A non-space delimiter always ends a field. */
			if (!e->ws_split)
				finish_field(e, true);
			e->ws_split = false;
		}
	}
}

/* ------------------------------------------------------- parameters */

static char *special_param(const char *name, bool *set)
{
	char buf[32];

	*set = true;
	switch (name[0]) {
	case '?':
		snprintf(buf, sizeof(buf), "%d", last_status);
		return xstrdup(buf);
	case '$':
		snprintf(buf, sizeof(buf), "%d", (int)shell_pid);
		return xstrdup(buf);
	case '!':
		if (!last_bg_pid) {
			*set = false;
			return NULL;
		}
		snprintf(buf, sizeof(buf), "%d", (int)last_bg_pid);
		return xstrdup(buf);
	case '#':
		snprintf(buf, sizeof(buf), "%d", params.argc);
		return xstrdup(buf);
	case '-':
		return xstrdup(option_string());
	case '0':
		return xstrdup(arg0);
	}
	if (isdigit((unsigned char)name[0])) {
		int i = atoi(name);
		if (i >= 1 && i <= params.argc)
			return xstrdup(params.argv[i - 1]);
		*set = false;
		return NULL;
	}
	*set = false;
	return NULL;
}

/* "$*" joins with the first IFS character; also used for unquoted $@. */
static char *join_params(void)
{
	const char *sep = ifs();
	size_t len = 1;

	for (int i = 0; i < params.argc; i++)
		len += strlen(params.argv[i]) + 1;
	char *s = xmalloc(len);
	s[0] = '\0';
	for (int i = 0; i < params.argc; i++) {
		if (i && *sep)
			strncat(s, sep, 1);
		strcat(s, params.argv[i]);
	}
	return s;
}

/* Look up a parameter; returns a malloc'd value or NULL if unset. */
static char *get_param(const char *name)
{
	bool set;
	char *v;

	if (strcmp(name, "@") == 0 || strcmp(name, "*") == 0)
		return params.argc ? join_params() : NULL;
	if (!isalpha((unsigned char)name[0]) && name[0] != '_')
		return special_param(name, &set);
	const char *val = var_get(name);
	v = val ? xstrdup(val) : NULL;
	return v;
}

static void unset_error(const char *name)
{
	sh_error("%s: parameter not set", name);
	expand_failed = true;
}

/* Remove the smallest or largest prefix or suffix matching pattern. */
static char *remove_pattern(const char *val, const char *pat, char op,
    bool longest)
{
	size_t len = strlen(val);
	char *tmp = xstrdup(val);

	if (op == '#') {
		for (size_t i = 0; i <= len; i++) {
			size_t k = longest ? len - i : i;
			char save = tmp[k];
			tmp[k] = '\0';
			int m = fnmatch(pat, tmp, 0);
			tmp[k] = save;
			if (m == 0) {
				char *r = xstrdup(val + k);
				free(tmp);
				return r;
			}
		}
	} else {
		for (size_t i = 0; i <= len; i++) {
			size_t k = longest ? i : len - i;
			if (fnmatch(pat, val + k, 0) == 0) {
				tmp[k] = '\0';
				return tmp;
			}
		}
	}
	free(tmp);
	return xstrdup(val);
}

static bool param_name(const char *s, size_t *len)
{
	if (isdigit((unsigned char)*s) || strchr("@*#?-$!", *s)) {
		*len = 1;
		return true;
	}
	if (!isalpha((unsigned char)*s) && *s != '_')
		return false;
	size_t n = 1;
	while (isalnum((unsigned char)s[n]) || s[n] == '_')
		n++;
	*len = n;
	return true;
}

static void insert_at(struct expansion *e, bool quoted, bool *atzero);

/* ${...}: inner is the text between the braces. */
static void braced(struct expansion *e, const char *inner, bool quoted,
    bool *atzero)
{
	size_t nlen;
	char name[256];

	if (inner[0] == '#' && inner[1] && param_name(inner + 1, &nlen) &&
	    inner[1 + nlen] == '\0') {
		/* ${#name}: length */
		memcpy(name, inner + 1, nlen);
		name[nlen] = '\0';
		char *v = get_param(name);
		if (!v && opt_nounset && strcmp(name, "@") && strcmp(name, "*")) {
			unset_error(name);
			return;
		}
		char buf[32];
		snprintf(buf, sizeof(buf), "%zu",
		    (strcmp(name, "@") == 0 || strcmp(name, "*") == 0) ?
		    (size_t)params.argc : (v ? strlen(v) : 0));
		free(v);
		insert(e, buf, quoted);
		return;
	}

	if (!param_name(inner, &nlen) || nlen >= sizeof(name)) {
		sh_error("${%s}: bad substitution", inner);
		expand_failed = true;
		return;
	}
	memcpy(name, inner, nlen);
	name[nlen] = '\0';
	const char *op = inner + nlen;

	if (*op == '\0') {
		if (strcmp(name, "@") == 0) {
			insert_at(e, quoted, atzero);
			return;
		}
		char *v = get_param(name);
		if (!v && opt_nounset && strcmp(name, "*"))
			unset_error(name);
		else if (v)
			insert(e, v, quoted);
		free(v);
		return;
	}

	bool colon = *op == ':';
	if (colon)
		op++;
	char *v = get_param(name);
	bool use_default = !v || (colon && !*v);
	const char *word = op + 1;

	switch (*op) {
	case '-':
		if (use_default) {
			char *w = expand_word(word, EXP_TILDE);
			insert(e, w, quoted);
			free(w);
		} else {
			insert(e, v, quoted);
		}
		break;
	case '=':
		if (use_default) {
			char *w = expand_word(word, EXP_TILDE);
			if (!isalpha((unsigned char)name[0]) && name[0] != '_') {
				sh_error("$%s: cannot assign", name);
				expand_failed = true;
			} else {
				var_set(name, w, 0);
				insert(e, w, quoted);
			}
			free(w);
		} else {
			insert(e, v, quoted);
		}
		break;
	case '?':
		if (use_default) {
			char *w = expand_word(word, EXP_TILDE);
			sh_error("%s: %s", name, *w ? w :
			    "parameter null or not set");
			free(w);
			expand_failed = true;
			if (!opt_interactive)
				sh_exit(1);
		} else {
			insert(e, v, quoted);
		}
		break;
	case '+':
		if (!use_default) {
			char *w = expand_word(word, EXP_TILDE);
			insert(e, w, quoted);
			free(w);
		}
		break;
	case '%':
	case '#': {
		char kind = *op;
		bool longest = op[1] == kind;
		if (colon) {
			sh_error("${%s}: bad substitution", inner);
			expand_failed = true;
			break;
		}
		if (!v && opt_nounset) {
			unset_error(name);
			break;
		}
		char *pat = expand_word(op + 1 + longest, EXP_PATTERN);
		char *r = remove_pattern(v ? v : "", pat, kind, longest);
		insert(e, r, quoted);
		free(r);
		free(pat);
		break;
	}
	default:
		sh_error("${%s}: bad substitution", inner);
		expand_failed = true;
		break;
	}
	free(v);
}

/* "$@" and $@ */
static void insert_at(struct expansion *e, bool quoted, bool *atzero)
{
	if (params.argc == 0) {
		if (quoted && atzero)
			*atzero = true;
		return;
	}
	if (!(e->flags & EXP_FIELDS)) {
		/* No fields to produce (e.g. an assignment): join them. */
		char *joined = join_params();
		insert(e, joined, quoted);
		free(joined);
		return;
	}
	for (int i = 0; i < params.argc; i++) {
		if (i > 0) {
			finish_field(e, quoted);
			e->ws_split = !quoted;
		}
		insert(e, params.argv[i], quoted);
	}
}

/* --------------------------------------------- command substitution */

char *command_output(const char *cmd)
{
	int fds[2];
	pid_t pid;
	char *out = NULL;
	size_t len = 0, cap = 0;
	int status;

	if (pipe(fds) < 0) {
		sh_error("pipe: %s", strerror(errno));
		return xstrdup("");
	}
	fflush(NULL);
	pid = fork();
	if (pid < 0) {
		sh_error("fork: %s", strerror(errno));
		close(fds[0]);
		close(fds[1]);
		return xstrdup("");
	}
	if (pid == 0) {
		close(fds[0]);
		if (fds[1] != 1) {
			dup2(fds[1], 1);
			close(fds[1]);
		}
		in_subshell = true;
		opt_interactive = false;
		job_control = false;
		reset_child_signals();
		exec_string(cmd, NULL);
		sh_exit(last_status);
	}
	close(fds[1]);
	for (;;) {
		if (len + 512 > cap) {
			cap = cap ? cap * 2 : 1024;
			out = xrealloc(out, cap);
		}
		ssize_t n = read(fds[0], out + len, cap - len - 1);
		if (n < 0 && errno == EINTR)
			continue;
		if (n <= 0)
			break;
		len += n;
	}
	close(fds[0]);
	while (waitpid(pid, &status, 0) < 0 && errno == EINTR)
		;
	last_status = wait_status(status);
	cmdsub_count++;

	if (!out)
		return xstrdup("");
	while (len && out[len - 1] == '\n')
		len--;
	out[len] = '\0';
	return out;
}

/* Inner text of `...`, with the backslash escapes it allows removed. */
static char *backquote_text(const char *s, size_t len, bool in_dquote)
{
	char *r = xmalloc(len + 1);
	size_t n = 0;

	for (size_t i = 0; i < len; i++) {
		if (s[i] == '\\' && i + 1 < len &&
		    (s[i + 1] == '$' || s[i + 1] == '`' || s[i + 1] == '\\' ||
		    (in_dquote && s[i + 1] == '"')))
			i++;
		r[n++] = s[i];
	}
	r[n] = '\0';
	return r;
}

/* ------------------------------------------------------- the scanner */

/* Handle a '$' at *pp; advances *pp past the expansion. */
static void dollar(struct expansion *e, const char **pp, bool quoted,
    bool *atzero)
{
	const char *p = *pp + 1;
	size_t len;

	if (p[0] == '(' && p[1] == '(') {
		/* $(( expr )): the inner text must be followed by "))". */
		len = subst_length(p + 2, ')');
		if (len && p[2 + len] == ')') {
			char *expr = xmalloc(len);
			memcpy(expr, p + 2, len - 1);
			expr[len - 1] = '\0';
			char *expanded = expand_word(expr, 0);
			long v;
			if (arith_eval(expanded, &v)) {
				char buf[32];
				snprintf(buf, sizeof(buf), "%ld", v);
				insert(e, buf, quoted);
			} else {
				expand_failed = true;
			}
			free(expanded);
			free(expr);
			*pp = p + 3 + len;
			return;
		}
		/* Not arithmetic after all: a subshell in $( ). */
	}
	if (p[0] == '(') {
		len = subst_length(p + 1, ')');
		if (!len) {
			add(e, '$', quoted);
			*pp = p;
			return;
		}
		char *cmd = xmalloc(len);
		memcpy(cmd, p + 1, len - 1);
		cmd[len - 1] = '\0';
		char *out = command_output(cmd);
		insert(e, out, quoted);
		free(out);
		free(cmd);
		*pp = p + 1 + len;
		return;
	}
	if (p[0] == '{') {
		len = subst_length(p + 1, '}');
		if (!len) {
			sh_error("bad substitution");
			expand_failed = true;
			*pp = p + strlen(p);
			return;
		}
		char *inner = xmalloc(len);
		memcpy(inner, p + 1, len - 1);
		inner[len - 1] = '\0';
		braced(e, inner, quoted, atzero);
		free(inner);
		*pp = p + 1 + len;
		return;
	}
	if (!param_name(p, &len)) {
		add(e, '$', quoted);
		*pp = p;
		return;
	}

	char name[256];
	if (len >= sizeof(name))
		len = sizeof(name) - 1;
	memcpy(name, p, len);
	name[len] = '\0';
	*pp = p + len;

	if (strcmp(name, "@") == 0) {
		insert_at(e, quoted, atzero);
		return;
	}
	if (strcmp(name, "*") == 0 && !quoted) {
		/* Unquoted $* behaves like unquoted $@. */
		insert_at(e, false, NULL);
		return;
	}
	char *v = get_param(name);
	if (!v) {
		if (opt_nounset && strcmp(name, "*") != 0)
			unset_error(name);
		return;
	}
	insert(e, v, quoted);
	free(v);
}

static void tilde(struct expansion *e, const char **pp)
{
	const char *p = *pp + 1;
	size_t n = strcspn(p, "/");
	char user[LOGIN_NAME_MAX + 1];
	const char *home = NULL;

	/* Only an unquoted, plain login name qualifies. */
	for (size_t i = 0; i < n; i++)
		if (strchr("\"'\\$`", p[i])) {
			add(e, '~', false);
			*pp = p;
			return;
		}
	if (n == 0) {
		home = var_get("HOME");
	} else if (n < sizeof(user)) {
		memcpy(user, p, n);
		user[n] = '\0';
		struct passwd *pw = getpwnam(user);
		if (pw)
			home = pw->pw_dir;
	}
	if (!home) {
		add(e, '~', false);
		*pp = p;
		return;
	}
	for (; *home; home++)
		add(e, *home, true);
	*pp = p + n;
}

static void scan_word(struct expansion *e, const char *word)
{
	bool heredoc = e->flags & EXP_HEREDOC;
	bool in_dq = false;
	size_t dq_start = 0;
	bool atzero = false;

	for (const char *p = word; *p;) {
		char c = *p;

		if (c == '~' && p == word && (e->flags & EXP_TILDE)) {
			tilde(e, &p);
		} else if (c == '\'' && !in_dq && !heredoc) {
			const char *end = strchr(p + 1, '\'');
			if (!end)
				end = p + strlen(p);
			for (p++; p < end; p++)
				add(e, *p, true);
			e->cur.nonempty = true;
			if (*p)
				p++;
		} else if (c == '"' && !heredoc) {
			in_dq = !in_dq;
			if (in_dq) {
				dq_start = e->cur.len;
				atzero = false;
			} else if (e->cur.len == dq_start && !atzero) {
				e->cur.nonempty = true;
			}
			p++;
		} else if (c == '\\') {
			char n = p[1];
			if (n == '\n') {
				p += 2;
			} else if (!n) {
				add(e, '\\', true);
				p++;
			} else if ((in_dq || heredoc) && !strchr("$`\"\\", n)) {
				add(e, '\\', true);
				p++;
			} else if (heredoc && n == '"') {
				add(e, '\\', true);
				p++;
			} else {
				add(e, n, true);
				p += 2;
			}
		} else if (c == '$') {
			dollar(e, &p, in_dq || heredoc, &atzero);
		} else if (c == '`') {
			size_t len = subst_length(p + 1, '`');
			if (!len) {
				add(e, c, in_dq);
				p++;
				continue;
			}
			char *cmd = backquote_text(p + 1, len - 1, in_dq);
			char *out = command_output(cmd);
			insert(e, out, in_dq || heredoc);
			free(out);
			free(cmd);
			p += 1 + len;
		} else {
			add(e, c, in_dq || heredoc);
			p++;
		}
	}
}

char **expand_words(char **words, int flags)
{
	struct expansion e = { .flags = flags };

	push_out(&e, NULL);
	e.nout = 0;
	for (char **w = words; w && *w; w++) {
		e.ws_split = false;
		scan_word(&e, *w);
		finish_field(&e, false);
	}
	free(e.cur.s);
	free(e.cur.quoted);
	return e.out;
}

/* Expand to exactly one string, without splitting or globbing. */
char *expand_word(const char *word, int flags)
{
	struct expansion e = { .flags = flags & ~(EXP_FIELDS | EXP_GLOB) };
	char *r;

	scan_word(&e, word);
	if (flags & EXP_PATTERN)
		r = field_pattern(&e.cur);
	else
		r = field_text(&e.cur);
	free(e.cur.s);
	free(e.cur.quoted);
	return r;
}
