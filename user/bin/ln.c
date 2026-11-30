/* SPDX-License-Identifier: BSD-2-Clause */
/* ln - link files */
#include <err.h>
#include <errno.h>
#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

int main(int argc, char **argv)
{
	bool symbolic = false, force = false;
	int status = 0, c;
	struct stat st;

	while ((c = getopt(argc, argv, "fsLP")) != -1) {
		switch (c) {
		case 'f': force = true; break;
		case 's': symbolic = true; break;
		case 'L':
		case 'P': break;
		default:
			fprintf(stderr, "usage: ln [-fs] src... dst\n");
			return 2;
		}
	}
	argc -= optind;
	argv += optind;
	if (argc < 1) {
		fprintf(stderr, "usage: ln [-fs] src... dst\n");
		return 2;
	}

	const char *dst = argc > 1 ? argv[argc - 1] : ".";
	int nsrc = argc > 1 ? argc - 1 : 1;
	bool dst_is_dir = stat(dst, &st) == 0 && S_ISDIR(st.st_mode);
	if (nsrc > 1 && !dst_is_dir)
		errx(1, "%s: not a directory", dst);

	for (int i = 0; i < nsrc; i++) {
		char path[PATH_MAX];
		const char *target = dst;
		if (dst_is_dir) {
			const char *base = strrchr(argv[i], '/');
			base = base && base[1] ? base + 1 : argv[i];
			snprintf(path, sizeof(path), "%s/%s", dst, base);
			target = path;
		}
		if (force && unlink(target) < 0 && errno != ENOENT) {
			warn("%s", target);
			status = 1;
			continue;
		}
		int r = symbolic ? symlink(argv[i], target) :
		    link(argv[i], target);
		if (r < 0) {
			warn("%s", target);
			status = 1;
		}
	}
	return status;
}
