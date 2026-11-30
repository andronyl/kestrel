/* SPDX-License-Identifier: BSD-2-Clause */
/* cmp - compare two files */
#include <err.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static FILE *open_arg(const char *path)
{
	FILE *f = strcmp(path, "-") == 0 ? stdin : fopen(path, "r");

	if (!f)
		err(2, "%s", path);
	return f;
}

int main(int argc, char **argv)
{
	bool list = false, silent = false;
	int c, status = 0;

	while ((c = getopt(argc, argv, "ls")) != -1) {
		if (c == 'l')
			list = true;
		else if (c == 's')
			silent = true;
		else
			return 2;
	}
	if (argc - optind != 2) {
		fprintf(stderr, "usage: cmp [-l | -s] file1 file2\n");
		return 2;
	}
	const char *n1 = argv[optind], *n2 = argv[optind + 1];
	FILE *f1 = open_arg(n1), *f2 = open_arg(n2);
	long long byte = 1, line = 1;

	for (;; byte++) {
		int a = getc(f1), b = getc(f2);
		if (a == EOF || b == EOF) {
			if (a != b) {
				if (!silent)
					fprintf(stderr, "cmp: EOF on %s\n",
					    a == EOF ? n1 : n2);
				status = 1;
			}
			break;
		}
		if (a != b) {
			status = 1;
			if (silent)
				break;
			if (!list) {
				printf("%s %s differ: char %lld, line %lld\n", n1,
				    n2, byte, line);
				break;
			}
			printf("%lld %o %o\n", byte, a, b);
		}
		if (a == '\n')
			line++;
	}
	return status;
}
