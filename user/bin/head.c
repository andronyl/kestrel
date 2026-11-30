/* SPDX-License-Identifier: BSD-2-Clause */
/* head - copy the first part of files */
#include <err.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

static void head(FILE *f, long lines)
{
	int c;

	while (lines > 0 && (c = getc(f)) != EOF) {
		putchar(c);
		if (c == '\n')
			lines--;
	}
}

int main(int argc, char **argv)
{
	long lines = 10;
	int status = 0, c;

	/* Accept the historical "-N" form as "-n N". */
	char nbuf[32];
	if (argc > 1 && argv[1][0] == '-' && argv[1][1] >= '0' &&
	    argv[1][1] <= '9') {
		snprintf(nbuf, sizeof(nbuf), "-n%s", argv[1] + 1);
		argv[1] = nbuf;
	}
	while ((c = getopt(argc, argv, "n:")) != -1) {
		if (c != 'n') {
			fprintf(stderr, "usage: head [-n count] [file...]\n");
			return 2;
		}
		char *end;
		lines = strtol(optarg, &end, 10);
		if (*end || lines < 0)
			errx(2, "invalid line count '%s'", optarg);
	}
	if (optind >= argc) {
		head(stdin, lines);
		return 0;
	}
	for (int i = optind; i < argc; i++) {
		FILE *f = fopen(argv[i], "r");
		if (!f) {
			warn("%s", argv[i]);
			status = 1;
			continue;
		}
		if (argc - optind > 1)
			printf("%s==> %s <==\n", i > optind ? "\n" : "", argv[i]);
		head(f, lines);
		fclose(f);
	}
	return status;
}
