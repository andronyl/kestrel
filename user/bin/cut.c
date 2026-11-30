/* SPDX-License-Identifier: BSD-2-Clause */
/* cut - cut out selected fields (-f), characters (-c) or bytes (-b) */
#include <err.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define MAXPOS	4096

static bool selected[MAXPOS + 2];
static bool open_end;		/* "N-": everything from N on */
static int open_from;

static void parse_list(const char *list)
{
	char *copy = strdup(list), *save, *tok;

	if (!copy)
		err(1, NULL);
	for (tok = strtok_r(copy, ",", &save); tok;
	    tok = strtok_r(NULL, ",", &save)) {
		char *dash = strchr(tok, '-');
		int lo, hi;
		if (!dash) {
			lo = hi = atoi(tok);
		} else {
			lo = dash == tok ? 1 : atoi(tok);
			if (!dash[1]) {
				if (!open_end || lo < open_from)
					open_from = lo;
				open_end = true;
				hi = MAXPOS;
			} else {
				hi = atoi(dash + 1);
			}
		}
		if (lo < 1 || hi < lo)
			errx(1, "invalid list '%s'", list);
		for (int i = lo; i <= hi && i <= MAXPOS; i++)
			selected[i] = true;
	}
	free(copy);
}

static bool want(int pos)
{
	return pos <= MAXPOS ? selected[pos] : open_end && pos >= open_from;
}

int main(int argc, char **argv)
{
	char mode = 0, delim = '\t';
	bool suppress = false;
	int c;

	while ((c = getopt(argc, argv, "b:c:f:d:sn")) != -1) {
		switch (c) {
		case 'b':
		case 'c':
		case 'f':
			mode = c;
			parse_list(optarg);
			break;
		case 'd':
			delim = optarg[0];
			break;
		case 's':
			suppress = true;
			break;
		case 'n':
			break;
		default:
			mode = 0;
			optind = argc;
			break;
		}
	}
	if (!mode) {
		fprintf(stderr, "usage: cut -b list | -c list | -f list [-d c] [-s] "
		    "[file...]\n");
		return 2;
	}

	int status = 0;
	int i = optind;
	do {
		FILE *f = stdin;
		if (i < argc && strcmp(argv[i], "-") != 0 &&
		    !(f = fopen(argv[i], "r"))) {
			warn("%s", argv[i]);
			status = 1;
			continue;
		}
		char *line = NULL;
		size_t cap = 0;
		ssize_t len;
		while ((len = getline(&line, &cap, f)) >= 0) {
			if (len && line[len - 1] == '\n')
				line[--len] = '\0';
			if (mode != 'f') {
				for (ssize_t k = 0; k < len; k++)
					if (want(k + 1))
						putchar(line[k]);
				putchar('\n');
				continue;
			}
			if (!strchr(line, delim)) {
				if (!suppress)
					puts(line);
				continue;
			}
			int field = 1;
			bool first = true;
			char *start = line;
			for (char *p = line;; p++) {
				if (*p != delim && *p)
					continue;
				if (want(field)) {
					if (!first)
						putchar(delim);
					fwrite(start, 1, p - start, stdout);
					first = false;
				}
				if (!*p)
					break;
				field++;
				start = p + 1;
			}
			putchar('\n');
		}
		free(line);
		if (f != stdin)
			fclose(f);
	} while (++i < argc);
	return status;
}
