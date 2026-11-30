/* SPDX-License-Identifier: BSD-2-Clause */
/* tail - copy the last part of a file */
#include <err.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* Read all of f into memory; files on this system are small. */
static char *slurp(FILE *f, size_t *len)
{
	size_t cap = 8192;
	char *buf = malloc(cap);
	size_t n;

	*len = 0;
	if (!buf)
		err(1, NULL);
	while ((n = fread(buf + *len, 1, cap - *len, f)) > 0) {
		*len += n;
		if (*len == cap && !(buf = realloc(buf, cap *= 2)))
			err(1, NULL);
	}
	return buf;
}

static void tail(FILE *f, long count, bool from_start, bool bytes)
{
	size_t len;
	char *buf = slurp(f, &len);
	size_t start;

	if (bytes) {
		if (from_start)
			start = count > 0 ? (size_t)count - 1 : 0;
		else
			start = (size_t)count < len ? len - count : 0;
	} else if (from_start) {
		long line = 1;
		for (start = 0; start < len && line < count; start++)
			if (buf[start] == '\n')
				line++;
	} else {
		start = len;
		/* A final newline does not start another line. */
		size_t i = len && buf[len - 1] == '\n' ? len - 1 : len;
		long seen = 0;
		while (i > 0) {
			if (buf[i - 1] == '\n' && ++seen == count)
				break;
			i--;
		}
		start = count ? i : len;
	}
	if (start < len)
		fwrite(buf + start, 1, len - start, stdout);
	free(buf);
}

int main(int argc, char **argv)
{
	long count = 10;
	bool from_start = false, bytes = false;
	int c;

	/* Accept the historical "-N" form as "-n N". */
	char nbuf[32];
	if (argc > 1 && argv[1][0] == '-' && argv[1][1] >= '0' &&
	    argv[1][1] <= '9') {
		snprintf(nbuf, sizeof(nbuf), "-n%s", argv[1] + 1);
		argv[1] = nbuf;
	}
	while ((c = getopt(argc, argv, "n:c:")) != -1) {
		if (c != 'n' && c != 'c') {
			fprintf(stderr, "usage: tail [-n [+]count | -c [+]count]"
			    " [file]\n");
			return 2;
		}
		bytes = c == 'c';
		from_start = optarg[0] == '+';
		char *end;
		count = strtol(optarg, &end, 10);
		if (*end)
			errx(2, "invalid count '%s'", optarg);
		if (count < 0)
			count = -count;
	}
	if (optind >= argc) {
		tail(stdin, count, from_start, bytes);
		return 0;
	}
	FILE *f = fopen(argv[optind], "r");
	if (!f)
		err(1, "%s", argv[optind]);
	tail(f, count, from_start, bytes);
	fclose(f);
	return 0;
}
