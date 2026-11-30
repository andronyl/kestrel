/* SPDX-License-Identifier: BSD-2-Clause */
/* rmdir - remove empty directories */
#include <err.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

int main(int argc, char **argv)
{
	int parents = 0, status = 0, c;

	while ((c = getopt(argc, argv, "p")) != -1) {
		if (c != 'p') {
			fprintf(stderr, "usage: rmdir [-p] dir...\n");
			return 2;
		}
		parents = 1;
	}
	for (int i = optind; i < argc; i++) {
		char *path = argv[i];
		if (rmdir(path) < 0) {
			warn("%s", path);
			status = 1;
			continue;
		}
		if (!parents)
			continue;
		for (char *slash; (slash = strrchr(path, '/')) && slash != path;) {
			*slash = '\0';
			while (slash > path && slash[-1] == '/')
				*--slash = '\0';
			if (rmdir(path) < 0) {
				warn("%s", path);
				status = 1;
				break;
			}
		}
	}
	return status;
}
