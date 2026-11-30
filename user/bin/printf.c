/* SPDX-License-Identifier: BSD-2-Clause */
/* printf - write formatted output (XCU printf) */
#include <ctype.h>
#include <err.h>
#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int status;

/* Print a string with backslash escapes; returns 1 on "\c". */
static int escapes(const char *s, size_t len, bool in_b)
{
	for (size_t i = 0; i < len; i++) {
		if (s[i] != '\\' || i + 1 == len) {
			putchar(s[i]);
			continue;
		}
		char c = s[++i];
		switch (c) {
		case 'a': putchar('\a'); break;
		case 'b': putchar('\b'); break;
		case 'f': putchar('\f'); break;
		case 'n': putchar('\n'); break;
		case 'r': putchar('\r'); break;
		case 't': putchar('\t'); break;
		case 'v': putchar('\v'); break;
		case '\\': putchar('\\'); break;
		case 'c':
			if (in_b)
				return 1;
			putchar('\\');
			putchar('c');
			break;
		default:
			if (c >= '0' && c <= '7') {
				/* %b allows a leading 0 before three digits. */
				int max = in_b && c == '0' ? 4 : 3, v = 0, n = 0;
				for (; n < max && i < len && s[i] >= '0' &&
				    s[i] <= '7'; n++)
					v = v * 8 + (s[i++] - '0');
				i--;
				putchar(v);
			} else {
				putchar('\\');
				putchar(c);
			}
		}
	}
	return 0;
}

static long long int_arg(const char *s)
{
	char *end;
	long long v;

	if (*s == '\'' || *s == '"')
		return (unsigned char)s[1];
	errno = 0;
	v = strtoll(s, &end, 0);
	if (*end || errno || end == s) {
		warnx("%s: invalid number", s);
		status = 1;
	}
	return v;
}

int main(int argc, char **argv)
{
	if (argc < 2) {
		fprintf(stderr, "usage: printf format [argument...]\n");
		return 2;
	}
	const char *fmt = argv[1];
	char **args = argv + 2;
	int nargs = argc - 2, ai = 0;

	/* The format is reused until the arguments are consumed. */
	do {
		int used_before = ai;
		for (const char *p = fmt; *p; p++) {
			if (*p == '\\') {
				size_t n = p[1] ? 2 : 1;
				if (p[1] >= '0' && p[1] <= '7')
					while (n < 4 && p[n] >= '0' && p[n] <= '7')
						n++;
				escapes(p, n, false);
				p += n - 1;
				continue;
			}
			if (*p != '%') {
				putchar(*p);
				continue;
			}
			if (p[1] == '%') {
				putchar('%');
				p++;
				continue;
			}

			char spec[64];
			size_t k = 0;
			spec[k++] = '%';
			for (p++; *p && strchr("-+ #0", *p) && k < 40; p++)
				spec[k++] = *p;
			for (; isdigit((unsigned char)*p) && k < 50; p++)
				spec[k++] = *p;
			if (*p == '.')
				for (spec[k++] = *p++; isdigit((unsigned char)*p) &&
				    k < 60; p++)
					spec[k++] = *p;
			char conv = *p;
			const char *arg = ai < nargs ? args[ai++] : NULL;

			switch (conv) {
			case 'd':
			case 'i':
				strcpy(spec + k, "lld");
				printf(spec, arg ? int_arg(arg) : 0LL);
				break;
			case 'o':
			case 'u':
			case 'x':
			case 'X':
				spec[k++] = 'l';
				spec[k++] = 'l';
				spec[k++] = conv;
				spec[k] = '\0';
				printf(spec, arg ? (unsigned long long)int_arg(arg) :
				    0ULL);
				break;
			case 'f': case 'F': case 'e': case 'E': case 'g': case 'G':
				spec[k++] = conv;
				spec[k] = '\0';
				printf(spec, arg ? strtod(arg, NULL) : 0.0);
				break;
			case 'c':
				if (arg && *arg)
					putchar(*arg);
				break;
			case 's':
				spec[k++] = 's';
				spec[k] = '\0';
				printf(spec, arg ? arg : "");
				break;
			case 'b':
				if (arg && escapes(arg, strlen(arg), true)) {
					fflush(stdout);
					return status;
				}
				break;
			default:
				errx(1, "%%%c: invalid conversion", conv);
			}
			if (!*p)
				break;
		}
		if (ai == used_before)
			break;
	} while (ai < nargs);

	fflush(stdout);
	return status;
}
