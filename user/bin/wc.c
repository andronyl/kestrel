/* SPDX-License-Identifier: BSD-2-Clause */
/* wc - word, line and byte count */
#include <ctype.h>
#include <err.h>
#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdio.h>
#include <unistd.h>

static bool show_lines, show_words, show_bytes;

static void report(long long l, long long w, long long b, const char *name)
{
	const char *sep = "";

	if (show_lines) {
		printf("%7lld", l);
		sep = " ";
	}
	if (show_words) {
		printf("%s%7lld", sep, w);
		sep = " ";
	}
	if (show_bytes)
		printf("%s%7lld", sep, b);
	if (name)
		printf(" %s", name);
	putchar('\n');
}

static int count(int fd, long long *l, long long *w, long long *b)
{
	char buf[8192];
	bool in_word = false;
	ssize_t n;

	*l = *w = *b = 0;
	while ((n = read(fd, buf, sizeof(buf))) != 0) {
		if (n < 0) {
			if (errno == EINTR)
				continue;
			return -1;
		}
		*b += n;
		for (ssize_t i = 0; i < n; i++) {
			unsigned char c = buf[i];
			if (c == '\n')
				(*l)++;
			if (isspace(c)) {
				in_word = false;
			} else if (!in_word) {
				in_word = true;
				(*w)++;
			}
		}
	}
	return 0;
}

int main(int argc, char **argv)
{
	long long tl = 0, tw = 0, tb = 0, l, w, b;
	int status = 0, c;

	while ((c = getopt(argc, argv, "clmw")) != -1) {
		switch (c) {
		case 'c':
		case 'm': show_bytes = true; break;
		case 'l': show_lines = true; break;
		case 'w': show_words = true; break;
		default:
			fprintf(stderr, "usage: wc [-clw] [file...]\n");
			return 2;
		}
	}
	if (!show_lines && !show_words && !show_bytes)
		show_lines = show_words = show_bytes = true;

	if (optind >= argc) {
		if (count(0, &l, &w, &b) < 0)
			err(1, "stdin");
		report(l, w, b, NULL);
		return 0;
	}
	for (int i = optind; i < argc; i++) {
		int fd = open(argv[i], O_RDONLY);
		if (fd < 0 || count(fd, &l, &w, &b) < 0) {
			warn("%s", argv[i]);
			status = 1;
			if (fd >= 0)
				close(fd);
			continue;
		}
		close(fd);
		report(l, w, b, argv[i]);
		tl += l;
		tw += w;
		tb += b;
	}
	if (argc - optind > 1)
		report(tl, tw, tb, "total");
	return status;
}
