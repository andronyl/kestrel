/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * echo - write arguments.  Follows the XSI behaviour: backslash escapes
 * are interpreted and "\c" suppresses further output.  As on most
 * systems, a leading "-n" also suppresses the newline.
 */
#include <stdio.h>
#include <string.h>

static int put_escaped(const char *s)
{
	for (; *s; s++) {
		if (*s != '\\') {
			putchar(*s);
			continue;
		}
		switch (*++s) {
		case 'a': putchar('\a'); break;
		case 'b': putchar('\b'); break;
		case 'c': return 1;
		case 'f': putchar('\f'); break;
		case 'n': putchar('\n'); break;
		case 'r': putchar('\r'); break;
		case 't': putchar('\t'); break;
		case 'v': putchar('\v'); break;
		case '\\': putchar('\\'); break;
		case '0': {
			int v = 0;
			for (int i = 0; i < 3 && s[1] >= '0' && s[1] <= '7'; i++)
				v = v * 8 + (*++s - '0');
			putchar(v);
			break;
		}
		case '\0':
			putchar('\\');
			return 0;
		default:
			putchar('\\');
			putchar(*s);
			break;
		}
	}
	return 0;
}

int main(int argc, char **argv)
{
	int i = 1;
	int newline = 1;

	if (argc > 1 && strcmp(argv[1], "-n") == 0) {
		newline = 0;
		i++;
	}
	for (; i < argc; i++) {
		if (put_escaped(argv[i]))
			return fflush(stdout) ? 1 : 0;
		if (i + 1 < argc)
			putchar(' ');
	}
	if (newline)
		putchar('\n');
	return fflush(stdout) ? 1 : 0;
}
