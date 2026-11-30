/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * test / [ (XCU test).  The POSIX rules for one to four arguments are
 * followed exactly; longer expressions are parsed with the XSI -a and -o
 * operators and parentheses.
 */
#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "sh.h"

struct test {
	char	**argv;
	int	argc;
	int	pos;
	bool	error;
};

static bool is_unary(const char *op)
{
	return op[0] == '-' && op[1] && !op[2] &&
	    strchr("bcdefghLnprSstuwxz", op[1]);
}

static bool is_binary(const char *op)
{
	static const char *const ops[] = {
		"=", "!=", "-eq", "-ne", "-gt", "-ge", "-lt", "-le",
		"-nt", "-ot", "-ef", NULL,
	};

	for (int i = 0; ops[i]; i++)
		if (strcmp(op, ops[i]) == 0)
			return true;
	return false;
}

static bool to_int(struct test *t, const char *s, long *v)
{
	char *end;

	errno = 0;
	*v = strtol(s, &end, 10);
	while (*end == ' ' || *end == '\t')
		end++;
	if (end == s || *end || errno) {
		sh_error("test: %s: integer expression expected", s);
		t->error = true;
		return false;
	}
	return true;
}

static bool unary(struct test *t, const char *op, const char *arg)
{
	struct stat st;

	switch (op[1]) {
	case 'n': return *arg != '\0';
	case 'z': return *arg == '\0';
	case 't': {
		long fd;
		return to_int(t, arg, &fd) && isatty(fd);
	}
	case 'h':
	case 'L':
		return lstat(arg, &st) == 0 && S_ISLNK(st.st_mode);
	case 'r': return access(arg, R_OK) == 0;
	case 'w': return access(arg, W_OK) == 0;
	case 'x': return access(arg, X_OK) == 0;
	}
	if (stat(arg, &st) < 0)
		return false;
	switch (op[1]) {
	case 'b': return S_ISBLK(st.st_mode);
	case 'c': return S_ISCHR(st.st_mode);
	case 'd': return S_ISDIR(st.st_mode);
	case 'e': return true;
	case 'f': return S_ISREG(st.st_mode);
	case 'g': return st.st_mode & S_ISGID;
	case 'p': return S_ISFIFO(st.st_mode);
	case 'S': return S_ISSOCK(st.st_mode);
	case 's': return st.st_size > 0;
	case 'u': return st.st_mode & S_ISUID;
	}
	return false;
}

static bool binary(struct test *t, const char *a, const char *op,
    const char *b)
{
	long x, y;

	if (strcmp(op, "=") == 0)
		return strcmp(a, b) == 0;
	if (strcmp(op, "!=") == 0)
		return strcmp(a, b) != 0;
	if (op[1] == 'n' && op[2] == 't') {
		struct stat sa, sb;
		if (stat(a, &sa) < 0)
			return false;
		return stat(b, &sb) < 0 || sa.st_mtime > sb.st_mtime;
	}
	if (op[1] == 'o' && op[2] == 't') {
		struct stat sa, sb;
		if (stat(b, &sb) < 0)
			return false;
		return stat(a, &sa) < 0 || sa.st_mtime < sb.st_mtime;
	}
	if (op[1] == 'e' && op[2] == 'f') {
		struct stat sa, sb;
		return stat(a, &sa) == 0 && stat(b, &sb) == 0 &&
		    sa.st_dev == sb.st_dev && sa.st_ino == sb.st_ino;
	}
	if (!to_int(t, a, &x) || !to_int(t, b, &y))
		return false;
	if (strcmp(op, "-eq") == 0) return x == y;
	if (strcmp(op, "-ne") == 0) return x != y;
	if (strcmp(op, "-gt") == 0) return x > y;
	if (strcmp(op, "-ge") == 0) return x >= y;
	if (strcmp(op, "-lt") == 0) return x < y;
	return x <= y;
}

/* General expressions: or := and (-o and)*; and := not (-a not)* */
static bool expr_or(struct test *t);

static const char *arg(struct test *t, int off)
{
	return t->pos + off < t->argc ? t->argv[t->pos + off] : NULL;
}

static bool primary(struct test *t)
{
	const char *a = arg(t, 0);

	if (!a) {
		sh_error("test: argument expected");
		t->error = true;
		return false;
	}
	if (strcmp(a, "!") == 0) {
		t->pos++;
		return !primary(t);
	}
	if (strcmp(a, "(") == 0) {
		t->pos++;
		bool v = expr_or(t);
		if (!arg(t, 0) || strcmp(arg(t, 0), ")") != 0) {
			sh_error("test: ')' expected");
			t->error = true;
			return false;
		}
		t->pos++;
		return v;
	}
	if (arg(t, 1) && is_binary(arg(t, 1)) && arg(t, 2)) {
		t->pos += 3;
		return binary(t, a, arg(t, -2), arg(t, -1));
	}
	if (is_unary(a) && arg(t, 1)) {
		t->pos += 2;
		return unary(t, a, arg(t, -1));
	}
	t->pos++;
	return *a != '\0';
}

static bool expr_and(struct test *t)
{
	bool v = primary(t);

	while (arg(t, 0) && strcmp(arg(t, 0), "-a") == 0) {
		t->pos++;
		v = primary(t) && v;
	}
	return v;
}

static bool expr_or(struct test *t)
{
	bool v = expr_and(t);

	while (arg(t, 0) && strcmp(arg(t, 0), "-o") == 0) {
		t->pos++;
		v = expr_and(t) || v;
	}
	return v;
}

static bool eval(struct test *t, char **a, int n)
{
	switch (n) {
	case 0:
		return false;
	case 1:
		return *a[0] != '\0';
	case 2:
		if (strcmp(a[0], "!") == 0)
			return *a[1] == '\0';
		if (is_unary(a[0]))
			return unary(t, a[0], a[1]);
		break;
	case 3:
		if (is_binary(a[1]))
			return binary(t, a[0], a[1], a[2]);
		if (strcmp(a[0], "!") == 0)
			return !eval(t, a + 1, 2);
		if (strcmp(a[0], "(") == 0 && strcmp(a[2], ")") == 0)
			return *a[1] != '\0';
		break;
	case 4:
		if (strcmp(a[0], "!") == 0)
			return !eval(t, a + 1, 3);
		if (strcmp(a[0], "(") == 0 && strcmp(a[3], ")") == 0)
			return eval(t, a + 1, 2);
		break;
	}
	t->argv = a;
	t->argc = n;
	t->pos = 0;
	bool v = expr_or(t);
	if (!t->error && t->pos < n) {
		sh_error("test: %s: unexpected operator", a[t->pos]);
		t->error = true;
	}
	return v;
}

int builtin_test(int argc, char **argv)
{
	struct test t = { 0 };

	if (strcmp(argv[0], "[") == 0) {
		if (strcmp(argv[argc - 1], "]") != 0) {
			sh_error("[: missing ']'");
			return 2;
		}
		argc--;
	}
	bool v = eval(&t, argv + 1, argc - 1);
	if (t.error)
		return 2;
	return v ? 0 : 1;
}
