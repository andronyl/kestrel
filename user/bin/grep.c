/* SPDX-License-Identifier: BSD-2-Clause */
/* grep - search files for a pattern */
#include <err.h>
#include <regex.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

static bool opt_count, opt_list, opt_number, opt_quiet, opt_invert;
static bool opt_fixed, opt_line, opt_icase, opt_nomsg, opt_names;

static char **patterns;
static regex_t *regs;
static size_t npatterns;

static void add_pattern(const char *list)
{
	/* A pattern operand may hold several newline-separated patterns. */
	const char *p = list;

	for (;;) {
		const char *nl = strchr(p, '\n');
		size_t len = nl ? (size_t)(nl - p) : strlen(p);
		patterns = realloc(patterns, (npatterns + 1) * sizeof(char *));
		if (!patterns || !(patterns[npatterns] = strndup(p, len)))
			err(2, NULL);
		npatterns++;
		if (!nl)
			break;
		p = nl + 1;
	}
}

static void add_pattern_file(const char *path)
{
	FILE *f = fopen(path, "r");
	char *line = NULL;
	size_t cap = 0;
	ssize_t len;

	if (!f)
		err(2, "%s", path);
	while ((len = getline(&line, &cap, f)) >= 0) {
		if (len && line[len - 1] == '\n')
			line[len - 1] = '\0';
		add_pattern(line);
	}
	free(line);
	fclose(f);
}

static bool fixed_match(const char *line, const char *pat)
{
	size_t plen = strlen(pat), llen = strlen(line);

	if (opt_line)
		return opt_icase ? strcasecmp(line, pat) == 0 :
		    strcmp(line, pat) == 0;
	for (size_t i = 0; i + plen <= llen; i++)
		if ((opt_icase ? strncasecmp(line + i, pat, plen) :
		    strncmp(line + i, pat, plen)) == 0)
			return true;
	return false;
}

static bool matches(const char *line)
{
	for (size_t i = 0; i < npatterns; i++) {
		if (opt_fixed) {
			if (fixed_match(line, patterns[i]))
				return true;
			continue;
		}
		if (regexec(&regs[i], line, 0, NULL, 0) == 0)
			return true;
	}
	return false;
}

/* Returns 0 if a line was selected, 1 if not, 2 on error. */
static int search(FILE *f, const char *name)
{
	char *line = NULL;
	size_t cap = 0;
	ssize_t len;
	long lineno = 0, count = 0;

	while ((len = getline(&line, &cap, f)) >= 0) {
		lineno++;
		if (len && line[len - 1] == '\n')
			line[--len] = '\0';
		if (matches(line) == opt_invert)
			continue;
		count++;
		if (opt_quiet)
			exit(0);
		if (opt_list) {
			puts(name);
			break;
		}
		if (opt_count)
			continue;
		if (opt_names)
			printf("%s:", name);
		if (opt_number)
			printf("%ld:", lineno);
		puts(line);
	}
	free(line);
	if (opt_count) {
		if (opt_names)
			printf("%s:", name);
		printf("%ld\n", count);
	}
	return count ? 0 : 1;
}

int main(int argc, char **argv)
{
	int cflags = REG_NOSUB, status = 1, c;
	bool have_pattern = false;

	while ((c = getopt(argc, argv, "EFGce:f:hilnqsvx")) != -1) {
		switch (c) {
		case 'E': cflags |= REG_EXTENDED; break;
		case 'F': opt_fixed = true; break;
		case 'G': cflags &= ~REG_EXTENDED; break;
		case 'c': opt_count = true; break;
		case 'e': add_pattern(optarg); have_pattern = true; break;
		case 'f': add_pattern_file(optarg); have_pattern = true; break;
		case 'h': opt_names = false; break;
		case 'i': opt_icase = true; cflags |= REG_ICASE; break;
		case 'l': opt_list = true; break;
		case 'n': opt_number = true; break;
		case 'q': opt_quiet = true; break;
		case 's': opt_nomsg = true; break;
		case 'v': opt_invert = true; break;
		case 'x': opt_line = true; break;
		default:
			fprintf(stderr, "usage: grep [-EFcilnqsvx] [-e pattern] "
			    "[-f file] [pattern] [file...]\n");
			return 2;
		}
	}
	if (!have_pattern) {
		if (optind >= argc) {
			fprintf(stderr, "usage: grep [-EFcilnqsvx] [-e pattern] "
			    "[-f file] [pattern] [file...]\n");
			return 2;
		}
		add_pattern(argv[optind++]);
	}

	if (!opt_fixed) {
		regs = calloc(npatterns, sizeof(regex_t));
		if (!regs)
			err(2, NULL);
		for (size_t i = 0; i < npatterns; i++) {
			char *pat = patterns[i];
			if (opt_line) {
				/* -x: anchor the whole pattern at both ends. */
				bool ere = cflags & REG_EXTENDED;
				if (asprintf(&pat, ere ? "^(%s)$" : "^\\(%s\\)$",
				    patterns[i]) < 0)
					err(2, NULL);
			}
			int e = regcomp(&regs[i], pat, cflags);
			if (e) {
				char msg[128];
				regerror(e, &regs[i], msg, sizeof(msg));
				errx(2, "%s: %s", patterns[i], msg);
			}
		}
	}

	if (argc - optind > 1)
		opt_names = true;
	if (optind >= argc)
		return search(stdin, "(standard input)");

	bool error = false;
	for (int i = optind; i < argc; i++) {
		FILE *f = strcmp(argv[i], "-") == 0 ? stdin : fopen(argv[i], "r");
		if (!f) {
			if (!opt_nomsg)
				warn("%s", argv[i]);
			error = true;
			continue;
		}
		if (search(f, argv[i]) == 0)
			status = 0;
		if (f != stdin)
			fclose(f);
	}
	return error && status != 0 ? 2 : status;
}
