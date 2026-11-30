/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * Arithmetic expansion: signed long integers with the C operators POSIX
 * requires, including assignment (=, +=, ...) to shell variables.
 * Precedence climbing over a hand-written scanner.
 */
#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sh.h"

struct arith {
	const char	*s;
	bool		error;
	int		skip;	/* >0 while evaluating an unused branch */
};

static long ternary(struct arith *a);

static void fail(struct arith *a, const char *msg)
{
	if (!a->error)
		sh_error("arithmetic: %s", msg);
	a->error = true;
}

static void ws(struct arith *a)
{
	while (isspace((unsigned char)*a->s))
		a->s++;
}

/* Used only for the single-character tokens ( ) ? : */
static bool eat(struct arith *a, char c)
{
	ws(a);
	if (*a->s != c)
		return false;
	a->s++;
	return true;
}

static long var_value(struct arith *a, const char *name)
{
	const char *v = var_get(name);
	char *end;
	long r;

	if (!v || !*v) {
		if (opt_nounset && !v) {
			fail(a, "variable not set");
		}
		return 0;
	}
	errno = 0;
	r = strtol(v, &end, 0);
	while (isspace((unsigned char)*end))
		end++;
	if (*end || errno)
		fail(a, "non-numeric variable value");
	return r;
}

static long assign_op(long cur, const char *op, long v, struct arith *a)
{
	switch (op[0]) {
	case '=': return v;
	case '+': return cur + v;
	case '-': return cur - v;
	case '*': return cur * v;
	case '/':
	case '%':
		if (v == 0) {
			fail(a, "division by zero");
			return 0;
		}
		return op[0] == '/' ? cur / v : cur % v;
	case '<': return cur << v;
	case '>': return cur >> v;
	case '&': return cur & v;
	case '^': return cur ^ v;
	case '|': return cur | v;
	}
	return v;
}

static long primary(struct arith *a)
{
	ws(a);
	if (eat(a, '(')) {
		long v = ternary(a);
		if (!eat(a, ')'))
			fail(a, "missing ')'");
		return v;
	}
	if (isdigit((unsigned char)*a->s)) {
		char *end;
		long v = strtol(a->s, &end, 0);
		if (isalnum((unsigned char)*end))
			fail(a, "bad number");
		a->s = end;
		return v;
	}
	if (isalpha((unsigned char)*a->s) || *a->s == '_') {
		const char *start = a->s;
		while (isalnum((unsigned char)*a->s) || *a->s == '_')
			a->s++;
		char name[128];
		size_t n = a->s - start;
		if (n >= sizeof(name)) {
			fail(a, "name too long");
			return 0;
		}
		memcpy(name, start, n);
		name[n] = '\0';

		static const char *const ops[] = {
			"<<=", ">>=", "+=", "-=", "*=", "/=", "%=", "&=",
			"^=", "|=", "=", NULL,
		};
		ws(a);
		for (int i = 0; ops[i]; i++) {
			size_t olen = strlen(ops[i]);
			if (strncmp(a->s, ops[i], olen) != 0)
				continue;
			if (olen == 1 && a->s[1] == '=')
				break;	/* "==" is comparison */
			a->s += olen;
			long rhs = ternary(a);
			long v = assign_op(var_value(a, name), ops[i], rhs, a);
			if (!a->skip && !a->error) {
				char buf[32];
				snprintf(buf, sizeof(buf), "%ld", v);
				if (!var_set(name, buf, 0))
					fail(a, "readonly variable");
			}
			return v;
		}
		return var_value(a, name);
	}
	fail(a, *a->s ? "syntax error" : "missing operand");
	return 0;
}

static long unary(struct arith *a)
{
	ws(a);
	if (*a->s == '+' && a->s[1] != '+') {
		a->s++;
		return unary(a);
	}
	if (*a->s == '-' && a->s[1] != '-') {
		a->s++;
		return -unary(a);
	}
	if (*a->s == '!' && a->s[1] != '=') {
		a->s++;
		return !unary(a);
	}
	if (*a->s == '~') {
		a->s++;
		return ~unary(a);
	}
	return primary(a);
}

/*
 * Recognise a binary operator at the cursor, longest match first, and
 * return its precedence (higher binds tighter), or 0.  Compound
 * assignments such as "+=" are not binary operators; primary() handles
 * them after a variable name.
 */
static int peek_binop(struct arith *a, const char **op)
{
	static const struct { const char *op; int prec; } two[] = {
		{ "||", 1 }, { "&&", 2 }, { "==", 6 }, { "!=", 6 },
		{ "<=", 7 }, { ">=", 7 }, { "<<", 8 }, { ">>", 8 },
	};
	static const struct { char op; int prec; } one[] = {
		{ '|', 3 }, { '^', 4 }, { '&', 5 }, { '<', 7 }, { '>', 7 },
		{ '+', 9 }, { '-', 9 }, { '*', 10 }, { '/', 10 }, { '%', 10 },
	};
	static const char *const one_str[] = {
		"|", "^", "&", "<", ">", "+", "-", "*", "/", "%",
	};
	const char *s;

	ws(a);
	s = a->s;
	if (strncmp(s, "<<=", 3) == 0 || strncmp(s, ">>=", 3) == 0)
		return 0;
	for (size_t i = 0; i < sizeof(two) / sizeof(two[0]); i++) {
		if (strncmp(s, two[i].op, 2) == 0) {
			*op = two[i].op;
			return two[i].prec;
		}
	}
	if (s[0] && s[1] == '=')
		return 0;
	for (size_t i = 0; i < sizeof(one) / sizeof(one[0]); i++) {
		if (s[0] == one[i].op) {
			*op = one_str[i];
			return one[i].prec;
		}
	}
	return 0;
}

static long binary(struct arith *a, int min_prec)
{
	long lhs = unary(a);
	const char *op;
	int prec;

	while ((prec = peek_binop(a, &op)) && prec >= min_prec) {
		a->s += strlen(op);
		bool short_circuit = (strcmp(op, "&&") == 0 && !lhs) ||
		    (strcmp(op, "||") == 0 && lhs);
		if (short_circuit)
			a->skip++;
		long rhs = binary(a, prec + 1);
		if (short_circuit)
			a->skip--;

		switch (op[0]) {
		case '|':
			lhs = op[1] ? (lhs || rhs) : (lhs | rhs);
			break;
		case '&':
			lhs = op[1] ? (lhs && rhs) : (lhs & rhs);
			break;
		case '^': lhs ^= rhs; break;
		case '=': lhs = lhs == rhs; break;
		case '!': lhs = lhs != rhs; break;
		case '<':
			lhs = op[1] == '<' ? lhs << rhs :
			    op[1] == '=' ? lhs <= rhs : lhs < rhs;
			break;
		case '>':
			lhs = op[1] == '>' ? lhs >> rhs :
			    op[1] == '=' ? lhs >= rhs : lhs > rhs;
			break;
		case '+': lhs += rhs; break;
		case '-': lhs -= rhs; break;
		case '*': lhs *= rhs; break;
		case '/':
		case '%':
			if (rhs == 0) {
				if (!a->skip)
					fail(a, "division by zero");
				lhs = 0;
			} else {
				lhs = op[0] == '/' ? lhs / rhs : lhs % rhs;
			}
			break;
		}
	}
	return lhs;
}

static long ternary(struct arith *a)
{
	long cond = binary(a, 1);

	if (!eat(a, '?'))
		return cond;
	if (!cond)
		a->skip++;
	long x = ternary(a);
	if (!cond)
		a->skip--;
	if (!eat(a, ':')) {
		fail(a, "expected ':'");
		return 0;
	}
	if (cond)
		a->skip++;
	long y = ternary(a);
	if (cond)
		a->skip--;
	return cond ? x : y;
}

bool arith_eval(const char *expr, long *result)
{
	struct arith a = { .s = expr };

	ws(&a);
	if (!*a.s) {
		*result = 0;
		return true;
	}
	*result = ternary(&a);
	ws(&a);
	if (*a.s && !a.error)
		fail(&a, "syntax error");
	return !a.error;
}
