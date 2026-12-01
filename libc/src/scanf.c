/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * The scanf family.  Supports %d %i %u %o %x %X %p %c %s %[...] %n %%
 * and %a %e %f %g, with assignment suppression (*), field widths, the
 * hh h l ll j z t L length modifiers, and POSIX's m (allocate the
 * string) for %c, %s and %[.
 *
 * Input comes one character at a time from a string or a stream, with
 * one character of push-back, as for a stream that is all there is.  So
 * like every scanf, a malformed number can consume a character or two
 * that do not end up in the number.
 */
#include <ctype.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct input {
	const char	*s;	/* string input, or */
	FILE		*f;	/* stream input */
	size_t		count;	/* characters consumed, for %n */
	bool		eof;
};

static int next(struct input *in)
{
	int c;

	if (in->s) {
		c = *in->s ? (unsigned char)*in->s++ : EOF;
	} else {
		c = getc_unlocked(in->f);
	}
	if (c == EOF)
		in->eof = true;
	else
		in->count++;
	return c;
}

static void unget(struct input *in, int c)
{
	if (c == EOF)
		return;
	in->count--;
	if (in->s)
		in->s--;
	else
		ungetc(c, in->f);
}

static int peek(struct input *in)
{
	int c = next(in);

	unget(in, c);
	return c;
}

static void skip_space(struct input *in)
{
	int c;

	while ((c = next(in)) != EOF && isspace(c))
		;
	unget(in, c);
}

static void store_int(void *p, int len, uintmax_t v)
{
	switch (len) {
	case -2: *(signed char *)p = v; break;
	case -1: *(short *)p = v; break;
	case 1:  *(long *)p = v; break;
	case 2:  *(long long *)p = v; break;
	default: *(int *)p = v; break;
	}
}

static int digit_value(int c)
{
	if (isdigit(c))
		return c - '0';
	if (isalpha(c))
		return tolower(c) - 'a' + 10;
	return 99;
}

/* Gather the characters of an integer in the given base (0: any). */
static size_t read_int(struct input *in, char *buf, size_t max, int base)
{
	size_t n = 0;
	int c = next(in);

	if ((c == '+' || c == '-') && n < max) {
		buf[n++] = c;
		c = next(in);
	}
	if (c == '0' && n < max && (base == 0 || base == 16)) {
		buf[n++] = c;
		c = next(in);
		if ((c == 'x' || c == 'X') && n < max) {
			int d = peek(in);
			if (isxdigit(d)) {
				buf[n++] = c;
				c = next(in);
				base = 16;
			}
		} else if (base == 0) {
			base = 8;
		}
	}
	if (base == 0)
		base = 10;
	while (c != EOF && n < max && digit_value(c) < base) {
		buf[n++] = c;
		c = next(in);
	}
	unget(in, c);
	buf[n] = '\0';
	return n;
}

/* Gather the characters of a floating-point number, as strtod reads it. */
static size_t read_float(struct input *in, char *buf, size_t max)
{
	size_t n = 0;
	int c = next(in);
	bool hex = false, digits = false;

	if ((c == '+' || c == '-') && n < max) {
		buf[n++] = c;
		c = next(in);
	}
	/* inf, infinity, nan */
	if (c == 'i' || c == 'I' || c == 'n' || c == 'N') {
		const char *word = (c == 'i' || c == 'I') ? "infinity" : "nan";
		size_t i = 0;
		while (word[i] && c != EOF && tolower(c) == word[i] && n < max) {
			buf[n++] = c;
			i++;
			c = next(in);
		}
		unget(in, c);
		buf[n] = '\0';
		return n;
	}
	if (c == '0' && n < max) {
		buf[n++] = c;
		digits = true;
		c = next(in);
		if ((c == 'x' || c == 'X') && n < max) {
			buf[n++] = c;
			hex = true;
			c = next(in);
		}
	}
	while (c != EOF && n < max &&
	    (hex ? isxdigit(c) : isdigit(c))) {
		buf[n++] = c;
		digits = true;
		c = next(in);
	}
	if (c == '.' && n < max) {
		buf[n++] = c;
		c = next(in);
		while (c != EOF && n < max && (hex ? isxdigit(c) : isdigit(c))) {
			buf[n++] = c;
			digits = true;
			c = next(in);
		}
	}
	if (digits && n < max && (hex ? (c == 'p' || c == 'P') :
	    (c == 'e' || c == 'E'))) {
		buf[n++] = c;
		c = next(in);
		if ((c == '+' || c == '-') && n < max) {
			buf[n++] = c;
			c = next(in);
		}
		while (c != EOF && n < max && isdigit(c)) {
			buf[n++] = c;
			c = next(in);
		}
	}
	unget(in, c);
	buf[n] = '\0';
	return n;
}

/* Does c belong to the scanset [set, set + len)? */
static bool in_set(const char *set, size_t len, int c)
{
	for (size_t i = 0; i < len; i++) {
		if (i + 2 < len && set[i + 1] == '-') {
			if (c >= (unsigned char)set[i] &&
			    c <= (unsigned char)set[i + 2])
				return true;
			i += 2;
		} else if (c == (unsigned char)set[i]) {
			return true;
		}
	}
	return false;
}

/* Where %c, %s and %[ put their characters, allocating for %m. */
struct sink {
	char	*buf;
	size_t	len, cap;
	char	**alloc;	/* %m: where the allocated string goes */
};

static bool sink_put(struct sink *k, char c)
{
	if (k->alloc) {
		if (k->len + 2 > k->cap) {
			size_t cap = k->cap ? k->cap * 2 : 32;
			char *nb = realloc(k->buf, cap);
			if (!nb)
				return false;
			k->buf = nb;
			k->cap = cap;
		}
	}
	if (k->buf)
		k->buf[k->len] = c;
	k->len++;
	return true;
}

static int engine(struct input *in, const char *fmt, va_list ap)
{
	int assigned = 0;
	char field[400];

	while (*fmt) {
		if (isspace((unsigned char)*fmt)) {
			while (isspace((unsigned char)*fmt))
				fmt++;
			skip_space(in);
			continue;
		}
		if (*fmt != '%' || fmt[1] == '%') {
			if (*fmt == '%') {
				fmt++;
				skip_space(in);
			}
			int c = next(in);
			if (c != (unsigned char)*fmt) {
				unget(in, c);
				return c == EOF && assigned == 0 ? EOF : assigned;
			}
			fmt++;
			continue;
		}
		fmt++;

		bool suppress = false, allocate = false;
		int width = 0, len = 0;
		if (*fmt == '*') {
			suppress = true;
			fmt++;
		}
		while (isdigit((unsigned char)*fmt))
			width = width * 10 + (*fmt++ - '0');
		if (*fmt == 'm') {
			allocate = true;
			fmt++;
		}
		for (;; fmt++) {
			if (*fmt == 'h')
				len = len == -1 ? -2 : -1;
			else if (*fmt == 'l')
				len = len == 1 ? 2 : 1;
			else if (*fmt == 'j' || *fmt == 'L' || *fmt == 'q')
				len = 2;
			else if (*fmt == 'z' || *fmt == 't')
				len = 1;
			else
				break;
		}

		char conv = *fmt++;
		if (conv == 'n') {
			if (!suppress)
				store_int(va_arg(ap, void *), len, in->count);
			continue;
		}
		if (conv != 'c' && conv != '[')
			skip_space(in);
		if (peek(in) == EOF)
			return assigned ? assigned : EOF;

		size_t max = width ? (size_t)width : sizeof(field) - 1;
		if (max > sizeof(field) - 1)
			max = sizeof(field) - 1;

		switch (conv) {
		case 'd': case 'i': case 'u': case 'o': case 'x': case 'X':
		case 'p': {
			int base = conv == 'd' || conv == 'u' ? 10 :
			    conv == 'o' ? 8 : conv == 'i' ? 0 : 16;
			size_t n = read_int(in, field, max, base);
			char *end;
			uintmax_t v = conv == 'd' || conv == 'i' ?
			    (uintmax_t)strtoll(field, &end, base) :
			    strtoull(field, &end, base);
			if (n == 0 || end == field)
				return assigned;
			if (!suppress) {
				if (conv == 'p')
					*va_arg(ap, void **) = (void *)(uintptr_t)v;
				else
					store_int(va_arg(ap, void *), len, v);
				assigned++;
			}
			break;
		}
		case 'f': case 'e': case 'g': case 'E': case 'G': case 'a':
		case 'A': case 'F': {
			size_t n = read_float(in, field, max);
			char *end;
			double v = strtod(field, &end);
			if (n == 0 || end == field)
				return assigned;
			if (!suppress) {
				if (len == 2)
					*va_arg(ap, long double *) = v;
				else if (len == 1)
					*va_arg(ap, double *) = v;
				else
					*va_arg(ap, float *) = v;
				assigned++;
			}
			break;
		}
		case 'c': case 's': case '[': {
			const char *set = NULL;
			size_t setlen = 0;
			bool negate = false;
			if (conv == '[') {
				negate = *fmt == '^';
				if (negate)
					fmt++;
				set = fmt;
				if (*fmt == ']')
					fmt++;
				while (*fmt && *fmt != ']')
					fmt++;
				setlen = fmt - set;
				if (*fmt)
					fmt++;
			}
			struct sink k = { NULL, 0, 0, NULL };
			if (!suppress) {
				if (allocate)
					k.alloc = va_arg(ap, char **);
				else
					k.buf = va_arg(ap, char *);
			}
			int limit = width ? width : conv == 'c' ? 1 : -1;
			int c;
			while (limit < 0 || (int)k.len < limit) {
				c = next(in);
				if (c == EOF)
					break;
				if ((conv == 's' && isspace(c)) || (conv == '[' &&
				    in_set(set, setlen, c) == negate)) {
					unget(in, c);
					break;
				}
				if (!sink_put(&k, c)) {
					free(k.buf);
					return assigned ? assigned : EOF;
				}
			}
			if (k.len == 0 || (conv == 'c' && (int)k.len < limit)) {
				if (k.alloc)
					free(k.buf);
				return assigned;
			}
			if (conv != 'c' && (k.buf || k.alloc))
				sink_put(&k, '\0');
			if (k.alloc)
				*k.alloc = k.buf;
			if (!suppress)
				assigned++;
			break;
		}
		default:
			return assigned;
		}
	}
	return assigned;
}

int vsscanf(const char *restrict str, const char *restrict fmt, va_list ap)
{
	struct input in = { .s = str };

	return engine(&in, fmt, ap);
}

int sscanf(const char *restrict s, const char *restrict fmt, ...)
{
	va_list ap;
	int n;

	va_start(ap, fmt);
	n = vsscanf(s, fmt, ap);
	va_end(ap);
	return n;
}

int vfscanf(FILE *restrict f, const char *restrict fmt, va_list ap)
{
	struct input in = { .f = f };
	int n;

	flockfile(f);
	n = engine(&in, fmt, ap);
	funlockfile(f);
	return n;
}

int fscanf(FILE *restrict f, const char *restrict fmt, ...)
{
	va_list ap;
	int n;

	va_start(ap, fmt);
	n = vfscanf(f, fmt, ap);
	va_end(ap);
	return n;
}

int vscanf(const char *restrict fmt, va_list ap)
{
	return vfscanf(stdin, fmt, ap);
}

int scanf(const char *restrict fmt, ...)
{
	va_list ap;
	int n;

	va_start(ap, fmt);
	n = vfscanf(stdin, fmt, ap);
	va_end(ap);
	return n;
}
