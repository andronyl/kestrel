/* SPDX-License-Identifier: BSD-2-Clause */
/* rm - remove directory entries */
#include <dirent.h>
#include <err.h>
#include <errno.h>
#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static bool force, recursive, interactive;

static bool confirm(const char *what, const char *path)
{
	char buf[16];

	fprintf(stderr, "rm: %s '%s'? ", what, path);
	if (!fgets(buf, sizeof(buf), stdin))
		return false;
	return buf[0] == 'y' || buf[0] == 'Y';
}

static int remove_path(const char *path)
{
	struct stat st;

	if (lstat(path, &st) < 0) {
		if (force && errno == ENOENT)
			return 0;
		warn("%s", path);
		return 1;
	}

	if (S_ISDIR(st.st_mode)) {
		if (!recursive) {
			warnx("%s: is a directory", path);
			return 1;
		}
		if (interactive && !confirm("descend into directory", path))
			return 0;
		DIR *d = opendir(path);
		if (!d) {
			warn("%s", path);
			return 1;
		}
		int status = 0;
		struct dirent *de;
		char child[PATH_MAX];
		while ((de = readdir(d))) {
			if (strcmp(de->d_name, ".") == 0 ||
			    strcmp(de->d_name, "..") == 0)
				continue;
			snprintf(child, sizeof(child), "%s/%s", path, de->d_name);
			status |= remove_path(child);
			/* Entries shift as we delete; start over. */
			rewinddir(d);
		}
		closedir(d);
		if (interactive && !confirm("remove directory", path))
			return status;
		if (rmdir(path) < 0) {
			warn("%s", path);
			return 1;
		}
		return status;
	}

	if (interactive && !confirm("remove", path))
		return 0;
	if (!force && !interactive && !S_ISLNK(st.st_mode) &&
	    access(path, W_OK) < 0 && isatty(0) &&
	    !confirm("remove write-protected file", path))
		return 0;
	if (unlink(path) < 0) {
		warn("%s", path);
		return 1;
	}
	return 0;
}

int main(int argc, char **argv)
{
	int status = 0, c;

	while ((c = getopt(argc, argv, "fiRr")) != -1) {
		switch (c) {
		case 'f':
			force = true;
			interactive = false;
			break;
		case 'i':
			interactive = true;
			force = false;
			break;
		case 'R':
		case 'r':
			recursive = true;
			break;
		default:
			fprintf(stderr, "usage: rm [-fiRr] file...\n");
			return 2;
		}
	}
	if (optind >= argc && !force) {
		fprintf(stderr, "usage: rm [-fiRr] file...\n");
		return 2;
	}
	for (int i = optind; i < argc; i++) {
		const char *base = strrchr(argv[i], '/');
		base = base ? base + 1 : argv[i];
		if (strcmp(base, ".") == 0 || strcmp(base, "..") == 0) {
			warnx("refusing to remove '%s'", argv[i]);
			status = 1;
			continue;
		}
		status |= remove_path(argv[i]);
	}
	return status;
}
