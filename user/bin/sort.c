/* SPDX-License-Identifier: BSD-2-Clause */
/* sort - sort lines of text files (-n -r -u -f -b -k field -t sep) */
#include <ctype.h>
#include <err.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static bool numeric, reverse, unique, fold, blanks;
static int key_field;		/* 1-based; 0 means the whole line */
static char separator;		/* 0: runs of blanks separate fields */

static char **lines;
static size_t nlines, cap;

static void read_lines(FILE *f)
{
	char *line = NULL;
	size_t n = 0;
	ssize_t len;

	while ((len = getline(&line, &n, f)) >= 0) {
		if (len && line[len - 1] == '\n')
			line[len - 1] = '\0';
		if (nlines == cap) {
			cap = cap ? cap * 2 : 256;
			lines = realloc(lines, cap * sizeof(char *));
			if (!lines)
				err(1, NULL);
		}
		lines[nlines] = strdup(line);
		if (!lines[nlines++])
			err(1, NULL);
	}
	free(line);
}

static const char *key(const char *s)
{
	for (int f = 1; f < key_field && *s; f++) {
		if (separator) {
			const char *p = strchr(s, separator);
			s = p ? p + 1 : s + strlen(s);
		} else {
			while (isblank((unsigned char)*s))
				s++;
			while (*s && !isblank((unsigned char)*s))
				s++;
		}
	}
	if (blanks || (numeric && !separator))
		while (isblank((unsigned char)*s))
			s++;
	return s;
}

static size_t key_len(const char *k)
{
	if (!key_field)
		return strlen(k);
	if (separator) {
		const char *p = strchr(k, separator);
		return p ? (size_t)(p - k) : strlen(k);
	}
	size_t n = 0;
	while (isblank((unsigned char)k[n]))
		n++;
	while (k[n] && !isblank((unsigned char)k[n]))
		n++;
	return n;
}

static int compare_keys(const char *a, const char *b)
{
	const char *ka = key(a), *kb = key(b);
	size_t la = key_len(ka), lb = key_len(kb);

	if (numeric) {
		double x = strtod(ka, NULL), y = strtod(kb, NULL);
		return x < y ? -1 : x > y;
	}
	for (size_t i = 0; i < la && i < lb; i++) {
		int x = (unsigned char)ka[i], y = (unsigned char)kb[i];
		if (fold) {
			x = toupper(x);
			y = toupper(y);
		}
		if (x != y)
			return x - y;
	}
	return la < lb ? -1 : la > lb;
}

static int compare(const void *pa, const void *pb)
{
	const char *a = *(char *const *)pa, *b = *(char *const *)pb;
	int r = compare_keys(a, b);

	/* Equal keys fall back to the whole line, unless -u. */
	if (r == 0 && !unique)
		r = strcmp(a, b);
	return reverse ? -r : r;
}

/* Our qsort is not stable; break ties by input position via merge sort. */
static void merge_sort(char **v, char **tmp, size_t n)
{
	if (n < 2)
		return;
	size_t mid = n / 2;
	merge_sort(v, tmp, mid);
	merge_sort(v + mid, tmp, n - mid);
	size_t i = 0, j = mid, k = 0;
	while (i < mid && j < n)
		tmp[k++] = compare(&v[j], &v[i]) < 0 ? v[j++] : v[i++];
	while (i < mid)
		tmp[k++] = v[i++];
	while (j < n)
		tmp[k++] = v[j++];
	memcpy(v, tmp, n * sizeof(*v));
}

int main(int argc, char **argv)
{
	FILE *out = stdout;
	int c;

	while ((c = getopt(argc, argv, "bfnruk:t:o:")) != -1) {
		switch (c) {
		case 'b': blanks = true; break;
		case 'f': fold = true; break;
		case 'n': numeric = true; break;
		case 'r': reverse = true; break;
		case 'u': unique = true; break;
		case 'k': key_field = atoi(optarg); break;
		case 't': separator = optarg[0]; break;
		case 'o':
			out = fopen(optarg, "w");
			if (!out)
				err(2, "%s", optarg);
			break;
		default:
			fprintf(stderr, "usage: sort [-bfnru] [-k field] "
			    "[-t char] [-o output] [file...]\n");
			return 2;
		}
	}
	if (optind >= argc)
		read_lines(stdin);
	for (int i = optind; i < argc; i++) {
		FILE *f = strcmp(argv[i], "-") == 0 ? stdin : fopen(argv[i], "r");
		if (!f)
			err(2, "%s", argv[i]);
		read_lines(f);
		if (f != stdin)
			fclose(f);
	}

	char **tmp = malloc((nlines ? nlines : 1) * sizeof(char *));
	if (!tmp)
		err(2, NULL);
	merge_sort(lines, tmp, nlines);

	for (size_t i = 0; i < nlines; i++) {
		if (unique && i > 0 && compare_keys(lines[i - 1], lines[i]) == 0)
			continue;
		fprintf(out, "%s\n", lines[i]);
	}
	return fclose(out) ? 2 : 0;
}
