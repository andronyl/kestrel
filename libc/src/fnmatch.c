/* SPDX-License-Identifier: BSD-2-Clause */
/* Shell-style pattern matching (POSIX fnmatch). */
#include <fnmatch.h>
#include <string.h>

/*
 * Match a bracket expression at *pp against c.  Returns 1 or 0 on a match
 * or mismatch and advances *pp past the ']', or -1 if the bracket is not
 * terminated (and so is an ordinary '[').
 */
static int bracket(const char **pp, char c, int flags)
{
	const char *p = *pp + 1;
	int negate = 0, match = 0;

	if (*p == '!' || *p == '^') {
		negate = 1;
		p++;
	}
	/* A ']' right after the '[' (or '!') is literal. */
	for (int first = 1; *p && (first || *p != ']'); first = 0) {
		char lo = *p++, hi;
		if (lo == '\\' && !(flags & FNM_NOESCAPE) && *p)
			lo = *p++;
		hi = lo;
		if (*p == '-' && p[1] && p[1] != ']') {
			hi = p[1];
			p += 2;
			if (hi == '\\' && !(flags & FNM_NOESCAPE) && *p)
				hi = *p++;
		}
		if ((unsigned char)c >= (unsigned char)lo &&
		    (unsigned char)c <= (unsigned char)hi)
			match = 1;
	}
	if (*p != ']')
		return -1;
	*pp = p + 1;
	return match != negate;
}

static int leading_period(const char *s, const char *start, int flags)
{
	if (*s != '.' || !(flags & FNM_PERIOD))
		return 0;
	return s == start || ((flags & FNM_PATHNAME) && s[-1] == '/');
}

static int match(const char *p, const char *s, const char *start, int flags)
{
	for (;;) {
		switch (*p) {
		case '\0':
			return *s ? FNM_NOMATCH : 0;
		case '?':
			if (!*s || ((flags & FNM_PATHNAME) && *s == '/') ||
			    leading_period(s, start, flags))
				return FNM_NOMATCH;
			p++, s++;
			break;
		case '*':
			while (*p == '*')
				p++;
			if (leading_period(s, start, flags))
				return FNM_NOMATCH;
			for (;; s++) {
				if (match(p, s, start, flags) == 0)
					return 0;
				if (!*s || ((flags & FNM_PATHNAME) && *s == '/'))
					return FNM_NOMATCH;
			}
		case '[': {
			if (!*s || ((flags & FNM_PATHNAME) && *s == '/') ||
			    leading_period(s, start, flags))
				return FNM_NOMATCH;
			const char *q = p;
			int r = bracket(&q, *s, flags);
			if (r < 0) {
				if (*s != '[')
					return FNM_NOMATCH;
				p++, s++;
			} else if (r == 0) {
				return FNM_NOMATCH;
			} else {
				p = q;
				s++;
			}
			break;
		}
		case '\\':
			if (!(flags & FNM_NOESCAPE) && p[1])
				p++;
			/* fall through */
		default:
			if (*p != *s)
				return FNM_NOMATCH;
			p++, s++;
			break;
		}
	}
}

int fnmatch(const char *pattern, const char *string, int flags)
{
	return match(pattern, string, string, flags);
}
