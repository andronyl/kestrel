/* SPDX-License-Identifier: BSD-2-Clause */
/* tr - translate characters (-d delete, -s squeeze, -c complement) */
#include <ctype.h>
#include <err.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

/* Expand ranges, classes and escapes of a tr operand into a byte list. */
static size_t expand(const char *s, unsigned char *out)
{
	size_t n = 0;

	while (*s && n < 4096) {
		if (s[0] == '[' && s[1] == ':') {
			const char *end = strstr(s + 2, ":]");
			if (end) {
				char cls[16];
				size_t len = end - (s + 2);
				if (len < sizeof(cls)) {
					memcpy(cls, s + 2, len);
					cls[len] = '\0';
					int (*fn)(int) = NULL;
					if (!strcmp(cls, "alpha")) fn = isalpha;
					else if (!strcmp(cls, "digit")) fn = isdigit;
					else if (!strcmp(cls, "alnum")) fn = isalnum;
					else if (!strcmp(cls, "upper")) fn = isupper;
					else if (!strcmp(cls, "lower")) fn = islower;
					else if (!strcmp(cls, "space")) fn = isspace;
					else if (!strcmp(cls, "blank")) fn = isblank;
					else if (!strcmp(cls, "punct")) fn = ispunct;
					else if (!strcmp(cls, "print")) fn = isprint;
					else if (!strcmp(cls, "cntrl")) fn = iscntrl;
					else if (!strcmp(cls, "xdigit")) fn = isxdigit;
					if (!fn)
						errx(1, "invalid class '%s'", cls);
					for (int c = 0; c < 256; c++)
						if (fn(c))
							out[n++] = c;
					s = end + 2;
					continue;
				}
			}
		}
		int c = (unsigned char)*s++;
		if (c == '\\' && *s) {
			switch (*s) {
			case 'n': c = '\n'; s++; break;
			case 't': c = '\t'; s++; break;
			case 'r': c = '\r'; s++; break;
			case '\\': c = '\\'; s++; break;
			default:
				if (*s >= '0' && *s <= '7') {
					c = 0;
					for (int i = 0; i < 3 && *s >= '0' &&
					    *s <= '7'; i++)
						c = c * 8 + (*s++ - '0');
				} else {
					c = (unsigned char)*s++;
				}
			}
		}
		if (s[0] == '-' && s[1]) {
			int hi = (unsigned char)s[1];
			s += 2;
			for (; c <= hi; c++)
				out[n++] = c;
			continue;
		}
		out[n++] = c;
	}
	return n;
}

int main(int argc, char **argv)
{
	bool del = false, squeeze = false, complement = false;
	unsigned char set1[4352], set2[4352];
	bool in1[256] = { false }, in2[256] = { false };
	unsigned char map[256];
	int c;

	while ((c = getopt(argc, argv, "cCds")) != -1) {
		switch (c) {
		case 'c':
		case 'C': complement = true; break;
		case 'd': del = true; break;
		case 's': squeeze = true; break;
		default: return 2;
		}
	}
	argc -= optind;
	argv += optind;
	if (argc < 1 || argc > 2 || (!del && !squeeze && argc != 2)) {
		fprintf(stderr, "usage: tr [-cds] string1 [string2]\n");
		return 2;
	}

	size_t n1 = expand(argv[0], set1);
	size_t n2 = argc > 1 ? expand(argv[1], set2) : 0;
	for (size_t i = 0; i < n1; i++)
		in1[set1[i]] = true;
	if (complement) {
		n1 = 0;
		for (int ch = 0; ch < 256; ch++) {
			in1[ch] = !in1[ch];
			if (in1[ch])
				set1[n1++] = ch;
		}
	}
	for (int ch = 0; ch < 256; ch++)
		map[ch] = ch;
	if (!del && n2) {
		for (size_t i = 0; i < n1; i++)
			map[set1[i]] = set2[i < n2 ? i : n2 - 1];
	}
	/* -s applies to the last operand's set. */
	const unsigned char *sq = (del || argc == 1) ? set1 : set2;
	size_t nsq = (del || argc == 1) ? n1 : n2;
	if (del && argc == 2) {
		sq = set2;
		nsq = n2;
	}
	for (size_t i = 0; i < nsq; i++)
		in2[sq[i]] = true;

	int last = -1;
	while ((c = getchar()) != EOF) {
		if (del && in1[c])
			continue;
		c = map[c];
		if (squeeze && in2[c] && c == last)
			continue;
		putchar(c);
		last = c;
	}
	return fflush(stdout) ? 1 : 0;
}
