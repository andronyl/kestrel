/* SPDX-License-Identifier: BSD-2-Clause */
/* getopt() as specified by POSIX: no argument permutation. */
#include <stdio.h>
#include <string.h>
#include <unistd.h>

char *optarg;
int optind = 1, opterr = 1, optopt;

static int nextchar;

int getopt(int argc, char *const argv[], const char *optstring)
{
	const char *arg, *spec;
	int quiet = optstring[0] == ':';

	if (optind == 0) {
		optind = 1;
		nextchar = 0;
	}
	if (nextchar == 0) {
		if (optind >= argc || !argv[optind] || argv[optind][0] != '-' ||
		    argv[optind][1] == '\0')
			return -1;
		if (strcmp(argv[optind], "--") == 0) {
			optind++;
			return -1;
		}
		nextchar = 1;
	}

	arg = argv[optind];
	optopt = arg[nextchar++];
	spec = optopt != ':' ? strchr(optstring, optopt) : NULL;

	if (!spec) {
		if (!arg[nextchar]) {
			optind++;
			nextchar = 0;
		}
		if (opterr && !quiet)
			fprintf(stderr, "%s: illegal option -- %c\n", argv[0],
			    optopt);
		return '?';
	}

	if (spec[1] != ':') {
		if (!arg[nextchar]) {
			optind++;
			nextchar = 0;
		}
		return optopt;
	}

	/* The option takes an argument: the rest of this word, or the next. */
	if (arg[nextchar]) {
		optarg = (char *)arg + nextchar;
		optind++;
	} else if (optind + 1 < argc) {
		optarg = argv[optind + 1];
		optind += 2;
	} else {
		optind++;
		nextchar = 0;
		if (quiet)
			return ':';
		if (opterr)
			fprintf(stderr, "%s: option requires an argument -- %c\n",
			    argv[0], optopt);
		return '?';
	}
	nextchar = 0;
	return optopt;
}
