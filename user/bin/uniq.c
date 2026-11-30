/* SPDX-License-Identifier: BSD-2-Clause */
/* uniq - report or filter out repeated lines */
#include <err.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int main(int argc, char **argv)
{
	bool count = false, only_dup = false, only_uniq = false;
	FILE *in = stdin, *out = stdout;
	char *prev = NULL, *line = NULL;
	size_t n = 0;
	long reps = 0;
	int c;

	while ((c = getopt(argc, argv, "cdu")) != -1) {
		switch (c) {
		case 'c': count = true; break;
		case 'd': only_dup = true; break;
		case 'u': only_uniq = true; break;
		default:
			fprintf(stderr, "usage: uniq [-c|-d|-u] [in [out]]\n");
			return 2;
		}
	}
	if (optind < argc && strcmp(argv[optind], "-") != 0 &&
	    !(in = fopen(argv[optind], "r")))
		err(1, "%s", argv[optind]);
	if (optind + 1 < argc && !(out = fopen(argv[optind + 1], "w")))
		err(1, "%s", argv[optind + 1]);

	for (;;) {
		ssize_t len = getline(&line, &n, in);
		if (len >= 0 && prev && strcmp(line, prev) == 0) {
			reps++;
			continue;
		}
		if (prev && !(only_dup && reps == 1) && !(only_uniq && reps > 1)) {
			if (count)
				fprintf(out, "%7ld %s", reps, prev);
			else
				fputs(prev, out);
		}
		if (len < 0)
			break;
		free(prev);
		prev = strdup(line);
		if (!prev)
			err(1, NULL);
		reps = 1;
	}
	return fclose(out) ? 1 : 0;
}
