/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * chown - change file ownership; also chgrp, by the name it is run as.
 *
 *   chown [-hR] owner[:group] file...
 *   chgrp [-hR] group file...
 */
#include <dirent.h>
#include <err.h>
#include <grp.h>
#include <limits.h>
#include <pwd.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static bool recursive, no_deref;
static uid_t uid = (uid_t)-1;
static gid_t gid = (gid_t)-1;

static bool numeric(const char *s, unsigned long *v)
{
	char *end;

	*v = strtoul(s, &end, 10);
	return *s && !*end;
}

static uid_t parse_user(const char *s)
{
	struct passwd *pw = getpwnam(s);
	unsigned long v;

	if (pw)
		return pw->pw_uid;
	if (numeric(s, &v))
		return v;
	errx(1, "%s: unknown user", s);
}

static gid_t parse_group(const char *s)
{
	struct group *gr = getgrnam(s);
	unsigned long v;

	if (gr)
		return gr->gr_gid;
	if (numeric(s, &v))
		return v;
	errx(1, "%s: unknown group", s);
}

static int change(const char *path, bool top)
{
	struct stat st;
	int status = 0;
	/* -h, and symbolic links met while recursing, are not followed. */
	bool follow = top && !no_deref;

	if ((follow ? stat(path, &st) : lstat(path, &st)) < 0) {
		warn("%s", path);
		return 1;
	}
	if ((follow ? chown(path, uid, gid) : lchown(path, uid, gid)) < 0) {
		warn("%s", path);
		status = 1;
	}
	if (recursive && S_ISDIR(st.st_mode)) {
		DIR *d = opendir(path);
		struct dirent *e;
		char child[PATH_MAX];
		if (!d) {
			warn("%s", path);
			return 1;
		}
		while ((e = readdir(d))) {
			if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
				continue;
			snprintf(child, sizeof(child), "%s/%s", path, e->d_name);
			status |= change(child, false);
		}
		closedir(d);
	}
	return status;
}

int main(int argc, char **argv)
{
	bool is_chgrp = strcmp(__progname, "chgrp") == 0;
	int c, status = 0;

	while ((c = getopt(argc, argv, "hRHLP")) != -1) {
		switch (c) {
		case 'h': no_deref = true; break;
		case 'R': recursive = true; break;
		case 'H': case 'L': case 'P': break;
		default:
			goto usage;
		}
	}
	if (argc - optind < 2)
		goto usage;

	char *spec = argv[optind++];
	if (is_chgrp) {
		gid = parse_group(spec);
	} else {
		char *colon = strchr(spec, ':');
		if (colon) {
			*colon = '\0';
			if (colon[1])
				gid = parse_group(colon + 1);
		}
		if (*spec)
			uid = parse_user(spec);
	}
	for (int i = optind; i < argc; i++)
		status |= change(argv[i], true);
	return status;

usage:
	fprintf(stderr, is_chgrp ? "usage: chgrp [-hR] group file...\n" :
	    "usage: chown [-hR] owner[:group] file...\n");
	return 2;
}
