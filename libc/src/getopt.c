/* SPDX-License-Identifier: BSD-2-Clause */
/* getopt() as specified by POSIX (no argument permutation), and getopt_long. */
#include <stdio.h>
#include <string.h>
#include <getopt.h>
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

/*
 * getopt_long (BSD and GNU): --name, --name=value and --name value, and
 * unambiguous abbreviations of names.  Like getopt() above, it stops at
 * the first operand rather than reordering argv.
 */
static int long_option(int argc, char *const argv[], const char *optstring,
    const struct option *opts, int *index, const char *name)
{
	const char *eq = strchr(name, '=');
	size_t len = eq ? (size_t)(eq - name) : strlen(name);
	int match = -1, quiet = optstring[0] == ':';

	for (int i = 0; opts[i].name; i++) {
		if (strncmp(opts[i].name, name, len) != 0)
			continue;
		if (strlen(opts[i].name) == len) {	/* exact */
			match = i;
			break;
		}
		if (match >= 0) {
			if (opterr && !quiet)
				fprintf(stderr, "%s: option '--%.*s' is "
				    "ambiguous\n", argv[0], (int)len, name);
			optind++;
			optopt = 0;
			return '?';
		}
		match = i;
	}
	optind++;
	if (match < 0) {
		if (opterr && !quiet)
			fprintf(stderr, "%s: unrecognized option '--%.*s'\n",
			    argv[0], (int)len, name);
		optopt = 0;
		return '?';
	}

	const struct option *o = &opts[match];
	optarg = NULL;
	if (eq) {
		if (o->has_arg == no_argument) {
			if (opterr && !quiet)
				fprintf(stderr, "%s: option '--%s' doesn't "
				    "allow an argument\n", argv[0], o->name);
			optopt = o->val;
			return '?';
		}
		optarg = (char *)eq + 1;
	} else if (o->has_arg == required_argument) {
		if (optind >= argc) {
			if (opterr && !quiet)
				fprintf(stderr, "%s: option '--%s' requires "
				    "an argument\n", argv[0], o->name);
			optopt = o->val;
			return quiet ? ':' : '?';
		}
		optarg = argv[optind++];
	}
	if (index)
		*index = match;
	if (o->flag) {
		*o->flag = o->val;
		return 0;
	}
	return o->val;
}

static int getopt_long_common(int argc, char *const argv[],
    const char *optstring, const struct option *opts, int *index,
    int long_only)
{
	if (optind == 0) {
		optind = 1;
		nextchar = 0;
	}
	if (nextchar == 0 && optind < argc && argv[optind] &&
	    argv[optind][0] == '-') {
		const char *a = argv[optind];
		if (a[1] == '-' && a[2])
			return long_option(argc, argv, optstring, opts, index,
			    a + 2);
		/* getopt_long_only: -name is long unless it is a short one. */
		if (long_only && a[1] && (a[2] || !strchr(optstring, a[1])))
			return long_option(argc, argv, optstring, opts, index,
			    a + 1);
	}
	return getopt(argc, argv, optstring);
}

int getopt_long(int argc, char *const argv[], const char *optstring,
    const struct option *opts, int *index)
{
	return getopt_long_common(argc, argv, optstring, opts, index, 0);
}

int getopt_long_only(int argc, char *const argv[], const char *optstring,
    const struct option *opts, int *index)
{
	return getopt_long_common(argc, argv, optstring, opts, index, 1);
}
