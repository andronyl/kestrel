/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * glob(): the paths a shell pattern names.
 *
 * The pattern is taken a path component at a time.  A component without
 * wildcards is just appended; one with them is matched with fnmatch()
 * against the entries of each directory reached so far.  Braces and
 * tildes, when asked for, are expanded first, into several patterns.
 */
#include <dirent.h>
#include <errno.h>
#include <fnmatch.h>
#include <glob.h>
#include <pwd.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

struct results {
	char	**v;
	size_t	n, cap;
};

static bool has_magic(const char *s, size_t len, bool noescape)
{
	for (size_t i = 0; i < len; i++) {
		if (s[i] == '\\' && !noescape) {
			i++;
			continue;
		}
		if (s[i] == '*' || s[i] == '?' || s[i] == '[')
			return true;
	}
	return false;
}

static int add(struct results *r, const char *path, bool mark)
{
	struct stat st;
	size_t len = strlen(path);
	bool slash = mark && len && path[len - 1] != '/' &&
	    stat(path, &st) == 0 && S_ISDIR(st.st_mode);
	char *copy = malloc(len + 2);

	if (!copy)
		return GLOB_NOSPACE;
	memcpy(copy, path, len);
	if (slash)
		copy[len++] = '/';
	copy[len] = '\0';
	if (r->n == r->cap) {
		size_t cap = r->cap ? r->cap * 2 : 16;
		char **v = realloc(r->v, cap * sizeof(*v));
		if (!v) {
			free(copy);
			return GLOB_NOSPACE;
		}
		r->v = v;
		r->cap = cap;
	}
	r->v[r->n++] = copy;
	return 0;
}

/* Remove the backslashes that quote characters in a literal component. */
static void unescape(char *s, bool noescape)
{
	char *d = s;

	if (noescape)
		return;
	for (; *s; s++) {
		if (*s == '\\' && s[1])
			s++;
		*d++ = *s;
	}
	*d = '\0';
}

/*
 * Match the rest of the pattern, rest, below the directory path (which
 * ends in / or is empty).
 */
static int expand(char *path, size_t plen, const char *rest, int flags,
    int (*errfunc)(const char *, int), struct results *r)
{
	bool noescape = flags & GLOB_NOESCAPE;
	const char *slash = strchr(rest, '/');
	size_t clen = slash ? (size_t)(slash - rest) : strlen(rest);
	const char *next = slash ? slash + 1 : NULL;
	int err;

	while (next && *next == '/')
		next++;
	if (!has_magic(rest, clen, noescape)) {
		if (plen + clen + 2 > 4096)
			return 0;
		memcpy(path + plen, rest, clen);
		path[plen + clen] = '\0';
		unescape(path + plen, noescape);
		size_t len = strlen(path);
		if (next) {
			path[len] = '/';
			path[len + 1] = '\0';
			return expand(path, len + 1, next, flags, errfunc, r);
		}
		struct stat st;
		return lstat(path, &st) == 0 ? add(r, path,
		    flags & GLOB_MARK) : 0;
	}

	char component[256];
	if (clen >= sizeof(component))
		return 0;
	memcpy(component, rest, clen);
	component[clen] = '\0';

	DIR *d = opendir(plen ? path : ".");
	if (!d) {
		if ((errfunc && errfunc(plen ? path : ".", errno)) ||
		    (flags & GLOB_ERR))
			return GLOB_ABORTED;
		return 0;
	}
	int fnflags = (noescape ? FNM_NOESCAPE : 0) |
	    (flags & GLOB_PERIOD ? 0 : FNM_PERIOD);
	struct dirent *de;
	err = 0;
	while (!err && (de = readdir(d))) {
		if (fnmatch(component, de->d_name, fnflags) != 0)
			continue;
		if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, ".."))
			if (component[0] != '.')
				continue;
		size_t nlen = strlen(de->d_name);
		if (plen + nlen + 2 > 4096)
			continue;
		memcpy(path + plen, de->d_name, nlen + 1);
		if (next) {
			struct stat st;
			if (stat(path, &st) < 0 || !S_ISDIR(st.st_mode))
				continue;
			path[plen + nlen] = '/';
			path[plen + nlen + 1] = '\0';
			err = expand(path, plen + nlen + 1, next, flags, errfunc,
			    r);
		} else {
			err = add(r, path, flags & GLOB_MARK);
		}
	}
	closedir(d);
	path[plen] = '\0';
	return err;
}

/* ~ or ~user at the start, to a home directory. */
static char *expand_tilde(const char *pattern)
{
	const char *end = strchr(pattern, '/');
	size_t len = end ? (size_t)(end - pattern) : strlen(pattern);
	const char *home = NULL;
	char *out;

	if (len == 1) {
		home = getenv("HOME");
		if (!home) {
			struct passwd *pw = getpwuid(getuid());
			home = pw ? pw->pw_dir : NULL;
		}
	} else {
		char user[256];
		if (len - 1 >= sizeof(user))
			return NULL;
		memcpy(user, pattern + 1, len - 1);
		user[len - 1] = '\0';
		struct passwd *pw = getpwnam(user);
		home = pw ? pw->pw_dir : NULL;
	}
	if (!home)
		return NULL;
	out = malloc(strlen(home) + strlen(pattern + len) + 1);
	if (out) {
		strcpy(out, home);
		strcat(out, pattern + len);
	}
	return out;
}

static int glob_one(const char *pattern, int flags,
    int (*errfunc)(const char *, int), struct results *r);

/* {a,b,c} to three patterns, recursively, leftmost braces first. */
static int expand_braces(const char *pattern, int flags,
    int (*errfunc)(const char *, int), struct results *r)
{
	const char *open = NULL, *p;
	int depth = 0;

	for (p = pattern; *p; p++) {
		if (*p == '\\' && !(flags & GLOB_NOESCAPE) && p[1]) {
			p++;
		} else if (*p == '{') {
			if (depth++ == 0)
				open = p;
		} else if (*p == '}' && depth && --depth == 0) {
			break;
		}
	}
	if (!open || !*p)
		return glob_one(pattern, flags & ~GLOB_BRACE, errfunc, r);

	const char *close = p, *start = open + 1;
	size_t pre = open - pattern;
	depth = 0;
	for (p = start; p <= close; p++) {
		if (*p == '{') {
			depth++;
		} else if (*p == '}' && depth) {
			depth--;
		} else if ((*p == ',' && !depth) || p == close) {
			size_t alt = p - start;
			char *one = malloc(pre + alt + strlen(close + 1) + 1);
			if (!one)
				return GLOB_NOSPACE;
			memcpy(one, pattern, pre);
			memcpy(one + pre, start, alt);
			strcpy(one + pre + alt, close + 1);
			int err = expand_braces(one, flags, errfunc, r);
			free(one);
			if (err)
				return err;
			start = p + 1;
		}
	}
	return 0;
}

static int glob_one(const char *pattern, int flags,
    int (*errfunc)(const char *, int), struct results *r)
{
	char path[4096];
	const char *p = pattern;
	size_t plen = 0;

	if (*p == '/') {
		path[0] = '/';
		plen = 1;
		while (*p == '/')
			p++;
	}
	path[plen] = '\0';
	if (!*p)
		return add(r, path, flags & GLOB_MARK);
	return expand(path, plen, p, flags, errfunc, r);
}

static int compare(const void *a, const void *b)
{
	return strcmp(*(char *const *)a, *(char *const *)b);
}

int glob(const char *restrict pattern, int flags,
    int (*errfunc)(const char *, int), glob_t *restrict g)
{
	struct results r = { NULL, 0, 0 };
	char *tilde = NULL;
	size_t offs = (flags & GLOB_DOOFFS) ? g->gl_offs : 0;
	size_t before = (flags & GLOB_APPEND) ? g->gl_pathc : 0;
	int err;

	if ((flags & GLOB_TILDE) && pattern[0] == '~' &&
	    (tilde = expand_tilde(pattern)))
		pattern = tilde;
	err = (flags & GLOB_BRACE) ? expand_braces(pattern, flags, errfunc,
	    &r) : glob_one(pattern, flags, errfunc, &r);
	if (!err && r.n == 0) {
		bool magic = has_magic(pattern, strlen(pattern),
		    flags & GLOB_NOESCAPE);
		if ((flags & GLOB_NOCHECK) || ((flags & GLOB_NOMAGIC) && !magic))
			err = add(&r, pattern, false);
		else
			err = GLOB_NOMATCH;
	}
	free(tilde);
	if (err && err != GLOB_NOMATCH) {
		for (size_t i = 0; i < r.n; i++)
			free(r.v[i]);
		free(r.v);
		return err;
	}
	if (err == GLOB_NOMATCH) {
		free(r.v);
		if (!(flags & GLOB_APPEND)) {
			g->gl_pathc = 0;
			g->gl_pathv = NULL;
		}
		return GLOB_NOMATCH;
	}
	if (!(flags & GLOB_NOSORT))
		qsort(r.v, r.n, sizeof(*r.v), compare);

	/* The result: offs NULLs, earlier paths, new paths, a NULL. */
	char **v = (flags & GLOB_APPEND) ? g->gl_pathv : NULL;
	v = realloc(v, (offs + before + r.n + 1) * sizeof(*v));
	if (!v) {
		for (size_t i = 0; i < r.n; i++)
			free(r.v[i]);
		free(r.v);
		return GLOB_NOSPACE;
	}
	if (!(flags & GLOB_APPEND))
		for (size_t i = 0; i < offs; i++)
			v[i] = NULL;
	memcpy(v + offs + before, r.v, r.n * sizeof(*v));
	v[offs + before + r.n] = NULL;
	free(r.v);
	g->gl_pathv = v;
	g->gl_pathc = before + r.n;
	g->gl_offs = offs;
	return 0;
}

void globfree(glob_t *g)
{
	if (!g->gl_pathv)
		return;
	for (size_t i = 0; i < g->gl_pathc; i++)
		free(g->gl_pathv[g->gl_offs + i]);
	free(g->gl_pathv);
	g->gl_pathv = NULL;
	g->gl_pathc = 0;
}
