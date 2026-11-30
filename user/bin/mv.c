/* SPDX-License-Identifier: BSD-2-Clause */
/* mv - move files.  Everything lives on one file system, so rename(2)
 * always suffices; a cross-device move is reported, not emulated. */
#include <err.h>
#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

int main(int argc, char **argv)
{
	bool interactive = false, force = false;
	int status = 0, c;
	struct stat st;

	while ((c = getopt(argc, argv, "fi")) != -1) {
		switch (c) {
		case 'f': force = true; interactive = false; break;
		case 'i': interactive = true; force = false; break;
		default:
			fprintf(stderr, "usage: mv [-fi] src... dst\n");
			return 2;
		}
	}
	argc -= optind;
	argv += optind;
	if (argc < 2) {
		fprintf(stderr, "usage: mv [-fi] src... dst\n");
		return 2;
	}

	const char *dst = argv[argc - 1];
	bool dst_is_dir = stat(dst, &st) == 0 && S_ISDIR(st.st_mode);
	if (argc > 2 && !dst_is_dir)
		errx(1, "%s: not a directory", dst);

	for (int i = 0; i < argc - 1; i++) {
		char path[PATH_MAX];
		const char *target = dst;
		if (dst_is_dir) {
			const char *base = strrchr(argv[i], '/');
			base = base && base[1] ? base + 1 : argv[i];
			snprintf(path, sizeof(path), "%s/%s", dst, base);
			target = path;
		}
		if (access(target, F_OK) == 0 && (interactive ||
		    (!force && access(target, W_OK) < 0 && isatty(0)))) {
			char ans[16];
			fprintf(stderr, "mv: overwrite '%s'? ", target);
			if (!fgets(ans, sizeof(ans), stdin) || (ans[0] | 32) != 'y')
				continue;
		}
		if (rename(argv[i], target) < 0) {
			warn("cannot move '%s' to '%s'", argv[i], target);
			status = 1;
		}
	}
	return status;
}
