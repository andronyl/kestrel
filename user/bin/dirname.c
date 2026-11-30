/* SPDX-License-Identifier: BSD-2-Clause */
/* dirname - return the directory portion of a pathname */
#include <libgen.h>
#include <stdio.h>

int main(int argc, char **argv)
{
	if (argc != 2) {
		fprintf(stderr, "usage: dirname string\n");
		return 2;
	}
	puts(dirname(argv[1]));
	return 0;
}
