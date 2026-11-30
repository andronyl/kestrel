/* SPDX-License-Identifier: BSD-2-Clause */
/* mkdir - make directories */
#include <err.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/*
 * Create each missing ancestor of path.  POSIX gives them the default
 * mode plus u+wx, so that the next level down can always be created.
 */
static int make_parents(char *path)
{
	struct stat st;

	for (char *p = path + 1; *p; p++) {
		if (*p != '/' || p[-1] == '/')
			continue;
		*p = '\0';
		int r = 0;
		if (stat(path, &st) < 0) {
			r = mkdir(path, 0777);
			if (r == 0 && stat(path, &st) == 0 &&
			    (st.st_mode & (S_IWUSR | S_IXUSR)) !=
			    (S_IWUSR | S_IXUSR))
				r = chmod(path, (st.st_mode & 07777) |
				    S_IWUSR | S_IXUSR);
		} else if (!S_ISDIR(st.st_mode)) {
			errno = ENOTDIR;
			r = -1;
		}
		if (r < 0)
			warn("%s", path);
		*p = '/';
		if (r < 0)
			return -1;
	}
	return 0;
}

int main(int argc, char **argv)
{
	mode_t mode = 0777;
	int parents = 0, status = 0, c;

	while ((c = getopt(argc, argv, "pm:")) != -1) {
		switch (c) {
		case 'p':
			parents = 1;
			break;
		case 'm': {
			char *end;
			mode = strtol(optarg, &end, 8);
			if (*end || mode > 07777)
				errx(2, "invalid mode '%s'", optarg);
			break;
		}
		default:
			fprintf(stderr, "usage: mkdir [-p] [-m mode] dir...\n");
			return 2;
		}
	}
	if (optind >= argc) {
		fprintf(stderr, "usage: mkdir [-p] [-m mode] dir...\n");
		return 2;
	}

	for (int i = optind; i < argc; i++) {
		char *path = argv[i];
		if (parents && make_parents(path) < 0) {
			status = 1;
			continue;
		}
		if (mkdir(path, mode) < 0) {
			struct stat st;
			if (parents && errno == EEXIST && stat(path, &st) == 0 &&
			    S_ISDIR(st.st_mode))
				continue;
			warn("%s", path);
			status = 1;
			continue;
		}
		/* -m sets the mode exactly, regardless of the umask. */
		if (mode != 0777 && chmod(path, mode) < 0) {
			warn("%s", path);
			status = 1;
		}
	}
	return status;
}
