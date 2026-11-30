/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * sscanf().  Supports %d %i %u %o %x %X %c %s %[...] %n %% and %f %e %g,
 * with assignment suppression, field widths and the hh h l ll j z length
 * modifiers.
 */
#include <ctype.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

int vsscanf(const char *restrict str, const char *restrict fmt, va_list ap)
{
	const char *s = str;
	int assigned = 0;

	while (*fmt) {
		if (isspace((unsigned char)*fmt)) {
			while (isspace((unsigned char)*fmt))
				fmt++;
			while (isspace((unsigned char)*s))
				s++;
			continue;
		}
		if (*fmt != '%' || fmt[1] == '%') {
			if (*fmt == '%') {
				fmt++;
				while (isspace((unsigned char)*s))
					s++;
			}
			if (*s != *fmt)
				break;
			s++, fmt++;
			continue;
		}
		fmt++;

		int suppress = 0, width = 0, len = 0;
		if (*fmt == '*') {
			suppress = 1;
			fmt++;
		}
		while (isdigit((unsigned char)*fmt))
			width = width * 10 + (*fmt++ - '0');
		for (;; fmt++) {
			if (*fmt == 'h')
				len = len == -1 ? -2 : -1;
			else if (*fmt == 'l')
				len = len == 1 ? 2 : 1;
			else if (*fmt == 'j' || *fmt == 'L')
				len = 2;
			else if (*fmt == 'z' || *fmt == 't')
				len = 1;
			else
				break;
		}

		char conv = *fmt++;
		if (conv == 'n') {
			if (!suppress)
				store_int(va_arg(ap, void *), len, s - str);
			continue;
		}
		if (conv != 'c' && conv != '[')
			while (isspace((unsigned char)*s))
				s++;
		if (!*s)
			return assigned ? assigned : EOF;

		/* Copy at most 'width' characters so strtol can't over-read. */
		char field[128];
		size_t max = width ? (size_t)width : sizeof(field) - 1;
		if (max > sizeof(field) - 1)
			max = sizeof(field) - 1;

		switch (conv) {
		case 'd': case 'i': case 'u': case 'o': case 'x': case 'X': {
			int base = conv == 'd' || conv == 'u' ? 10 :
			    conv == 'o' ? 8 : conv == 'i' ? 0 : 16;
			size_t n = strnlen(s, max);
			memcpy(field, s, n);
			field[n] = '\0';
			char *end;
			uintmax_t v = conv == 'd' || conv == 'i' ?
			    (uintmax_t)strtoll(field, &end, base) :
			    strtoull(field, &end, base);
			if (end == field)
				return assigned;
			s += end - field;
			if (!suppress) {
				store_int(va_arg(ap, void *), len, v);
				assigned++;
			}
			break;
		}
		case 'f': case 'e': case 'g': case 'E': case 'G': case 'a': {
			size_t n = strnlen(s, max);
			memcpy(field, s, n);
			field[n] = '\0';
			char *end;
			double v = strtod(field, &end);
			if (end == field)
				return assigned;
			s += end - field;
			if (!suppress) {
				if (len >= 1)
					*va_arg(ap, double *) = v;
				else
					*va_arg(ap, float *) = v;
				assigned++;
			}
			break;
		}
		case 'c': {
			int n = width ? width : 1;
			char *out = suppress ? NULL : va_arg(ap, char *);
			for (int i = 0; i < n; i++, s++) {
				if (!*s)
					return assigned;
				if (out)
					out[i] = *s;
			}
			if (out)
				assigned++;
			break;
		}
		case 's': {
			char *out = suppress ? NULL : va_arg(ap, char *);
			int n = 0;
			while (*s && !isspace((unsigned char)*s) &&
			    (!width || n < width)) {
				if (out)
					out[n] = *s;
				n++, s++;
			}
			if (out) {
				out[n] = '\0';
				assigned++;
			}
			break;
		}
		case '[': {
			int negate = *fmt == '^';
			if (negate)
				fmt++;
			const char *set = fmt;
			if (*fmt == ']')
				fmt++;
			while (*fmt && *fmt != ']')
				fmt++;
			size_t setlen = fmt - set;
			if (*fmt)
				fmt++;
			char *out = suppress ? NULL : va_arg(ap, char *);
			int n = 0;
			while (*s && (!width || n < width)) {
				int in = 0;
				for (size_t i = 0; i < setlen; i++) {
					if (i + 2 < setlen && set[i + 1] == '-') {
						if (*s >= set[i] && *s <= set[i + 2])
							in = 1;
						i += 2;
					} else if (*s == set[i]) {
						in = 1;
					}
				}
				if (in == negate)
					break;
				if (out)
					out[n] = *s;
				n++, s++;
			}
			if (n == 0)
				return assigned;
			if (out) {
				out[n] = '\0';
				assigned++;
			}
			break;
		}
		default:
			return assigned;
		}
	}
	return assigned;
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
