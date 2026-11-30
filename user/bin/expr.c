/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * expr - evaluate arguments as an expression.  Operators, loosest first:
 * |  &  = > >= < <= !=  + -  * / %  :
 */
#include <ctype.h>
#include <err.h>
#include <errno.h>
#include <regex.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct val {
	bool	is_num;
	long	n;
	char	*s;
};

static char **av;
static int ac, pos;

static bool to_num(const char *s, long *n)
{
	char *end;

	if (!*s)
		return false;
	errno = 0;
	*n = strtol(s, &end, 10);
	return !*end && !errno;
}

static struct val mk_num(long n)
{
	return (struct val){ true, n, NULL };
}

static struct val mk_str(char *s)
{
	struct val v = { false, 0, s };
	v.is_num = to_num(s, &v.n);
	return v;
}

static char *as_str(struct val v)
{
	if (v.s)
		return v.s;
	char *s = malloc(24);
	if (!s)
		err(3, NULL);
	snprintf(s, 24, "%ld", v.n);
	return s;
}

static bool is_null(struct val v)
{
	return v.is_num ? v.n == 0 : !*v.s;
}

static const char *peek(void)
{
	return pos < ac ? av[pos] : NULL;
}

static bool take(const char *op)
{
	if (peek() && strcmp(peek(), op) == 0) {
		pos++;
		return true;
	}
	return false;
}

static struct val parse_or(void);

static struct val primary(void)
{
	if (pos >= ac)
		errx(2, "syntax error: missing operand");
	if (take("(")) {
		struct val v = parse_or();
		if (!take(")"))
			errx(2, "syntax error: expected ')'");
		return v;
	}
	return mk_str(av[pos++]);
}

static struct val match(void)
{
	struct val v = primary();

	while (take(":")) {
		struct val p = primary();
		char *pat, *s = as_str(v);
		regex_t re;
		regmatch_t m[2];

		/* The pattern is anchored at the start. */
		if (asprintf(&pat, "^%s", as_str(p)) < 0)
			err(3, NULL);
		if (regcomp(&re, pat, 0))
			errx(2, "invalid regular expression '%s'", as_str(p));
		bool hit = regexec(&re, s, 2, m, 0) == 0;
		if (re.re_nsub > 0) {
			/* With \( \): the matched subexpression, as a string. */
			v = mk_str(hit && m[1].rm_so >= 0 ?
			    strndup(s + m[1].rm_so, m[1].rm_eo - m[1].rm_so) :
			    "");
		} else {
			v = mk_num(hit ? m[0].rm_eo : 0);
		}
		regfree(&re);
		free(pat);
	}
	return v;
}

static long need_num(struct val v)
{
	if (!v.is_num)
		errx(2, "non-integer argument");
	return v.n;
}

static struct val mul(void)
{
	struct val v = match();

	for (;;) {
		char op;
		if (take("*"))
			op = '*';
		else if (take("/"))
			op = '/';
		else if (take("%"))
			op = '%';
		else
			return v;
		long a = need_num(v), b = need_num(match());
		if (op != '*' && b == 0)
			errx(2, "division by zero");
		v = mk_num(op == '*' ? a * b : op == '/' ? a / b : a % b);
	}
}

static struct val add(void)
{
	struct val v = mul();

	for (;;) {
		bool plus;
		if (take("+"))
			plus = true;
		else if (take("-"))
			plus = false;
		else
			return v;
		long a = need_num(v), b = need_num(mul());
		v = mk_num(plus ? a + b : a - b);
	}
}

static struct val cmp(void)
{
	struct val v = add();
	static const char *const ops[] = { "=", "!=", "<", "<=", ">", ">=",
	    NULL };

	for (;;) {
		int op = -1;
		for (int i = 0; ops[i]; i++)
			if (peek() && strcmp(peek(), ops[i]) == 0)
				op = i;
		if (op < 0)
			return v;
		pos++;
		struct val r = add();
		int c = v.is_num && r.is_num ? (v.n > r.n) - (v.n < r.n) :
		    strcoll(as_str(v), as_str(r));
		bool res = op == 0 ? c == 0 : op == 1 ? c != 0 : op == 2 ? c < 0 :
		    op == 3 ? c <= 0 : op == 4 ? c > 0 : c >= 0;
		v = mk_num(res);
	}
}

static struct val parse_and(void)
{
	struct val v = cmp();

	while (take("&")) {
		struct val r = cmp();
		if (is_null(v) || is_null(r))
			v = mk_num(0);
	}
	return v;
}

static struct val parse_or(void)
{
	struct val v = parse_and();

	while (take("|")) {
		struct val r = parse_and();
		if (is_null(v))
			v = r;
	}
	return v;
}

int main(int argc, char **argv)
{
	av = argv + 1;
	ac = argc - 1;
	if (ac > 0 && strcmp(av[0], "--") == 0) {
		av++;
		ac--;
	}
	struct val v = parse_or();
	if (pos < ac)
		errx(2, "syntax error: unexpected '%s'", av[pos]);
	puts(as_str(v));
	return is_null(v) ? 1 : 0;
}
