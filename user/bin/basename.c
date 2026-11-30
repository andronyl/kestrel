/* SPDX-License-Identifier: BSD-2-Clause */
/* basename - return the non-directory portion of a pathname */
#include <libgen.h>
#include <stdio.h>
#include <string.h>

int main(int argc, char **argv)
{
	if (argc < 2 || argc > 3) {
		fprintf(stderr, "usage: basename string [suffix]\n");
		return 2;
	}
	char *b = basename(argv[1]);
	if (argc == 3) {
		size_t bl = strlen(b), sl = strlen(argv[2]);
		if (sl < bl && strcmp(b + bl - sl, argv[2]) == 0)
			b[bl - sl] = '\0';
	}
	puts(b);
	return 0;
}
