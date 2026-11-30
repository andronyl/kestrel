/* SPDX-License-Identifier: BSD-2-Clause */
/* cp - copy files */
#include <dirent.h>
#include <err.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static bool recursive, preserve, force, interactive;

static int copy_file(const char *src, const char *dst, const struct stat *st)
{
	char buf[8192];
	int in, out, status = 0;
	ssize_t n;

	if (interactive && access(dst, F_OK) == 0) {
		char ans[16];
		fprintf(stderr, "cp: overwrite '%s'? ", dst);
		if (!fgets(ans, sizeof(ans), stdin) || (ans[0] | 32) != 'y')
			return 0;
	}
	in = open(src, O_RDONLY);
	if (in < 0) {
		warn("%s", src);
		return 1;
	}
	out = open(dst, O_WRONLY | O_CREAT | O_TRUNC, st->st_mode & 0777);
	if (out < 0 && force && unlink(dst) == 0)
		out = open(dst, O_WRONLY | O_CREAT | O_TRUNC, st->st_mode & 0777);
	if (out < 0) {
		warn("%s", dst);
		close(in);
		return 1;
	}
	while ((n = read(in, buf, sizeof(buf))) > 0) {
		for (ssize_t off = 0; off < n;) {
			ssize_t w = write(out, buf + off, n - off);
			if (w < 0) {
				warn("%s", dst);
				status = 1;
				goto done;
			}
			off += w;
		}
	}
	if (n < 0) {
		warn("%s", src);
		status = 1;
	}
done:
	close(in);
	if (close(out) < 0) {
		warn("%s", dst);
		status = 1;
	}
	if (preserve) {
		struct timespec ts[2] = { st->st_atim, st->st_mtim };
		utimensat(AT_FDCWD, dst, ts, 0);
		chmod(dst, st->st_mode & 07777);
	}
	return status;
}

static int copy(const char *src, const char *dst)
{
	struct stat st, dst_st;

	if (stat(src, &st) < 0) {
		warn("%s", src);
		return 1;
	}
	if (stat(dst, &dst_st) == 0 && st.st_dev == dst_st.st_dev &&
	    st.st_ino == dst_st.st_ino) {
		warnx("'%s' and '%s' are the same file", src, dst);
		return 1;
	}
	if (!S_ISDIR(st.st_mode))
		return copy_file(src, dst, &st);

	if (!recursive) {
		warnx("%s: is a directory (not copied)", src);
		return 1;
	}
	if (mkdir(dst, st.st_mode | S_IRWXU) < 0 && errno != EEXIST) {
		warn("%s", dst);
		return 1;
	}

	DIR *d = opendir(src);
	if (!d) {
		warn("%s", src);
		return 1;
	}
	int status = 0;
	struct dirent *de;
	char s[PATH_MAX], t[PATH_MAX];
	while ((de = readdir(d))) {
		if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0)
			continue;
		snprintf(s, sizeof(s), "%s/%s", src, de->d_name);
		snprintf(t, sizeof(t), "%s/%s", dst, de->d_name);
		status |= copy(s, t);
	}
	closedir(d);
	chmod(dst, st.st_mode & 07777);
	return status;
}

int main(int argc, char **argv)
{
	int status = 0, c;
	struct stat st;

	while ((c = getopt(argc, argv, "fiPpRr")) != -1) {
		switch (c) {
		case 'f': force = true; interactive = false; break;
		case 'i': interactive = true; force = false; break;
		case 'p': preserve = true; break;
		case 'R':
		case 'r': recursive = true; break;
		case 'P': break;
		default:
			fprintf(stderr, "usage: cp [-fipR] src... dst\n");
			return 2;
		}
	}
	argc -= optind;
	argv += optind;
	if (argc < 2) {
		fprintf(stderr, "usage: cp [-fipR] src... dst\n");
		return 2;
	}

	const char *dst = argv[argc - 1];
	bool dst_is_dir = stat(dst, &st) == 0 && S_ISDIR(st.st_mode);
	if (argc > 2 && !dst_is_dir)
		errx(1, "%s: not a directory", dst);

	for (int i = 0; i < argc - 1; i++) {
		if (dst_is_dir) {
			char path[PATH_MAX];
			const char *base = strrchr(argv[i], '/');
			base = base && base[1] ? base + 1 : argv[i];
			snprintf(path, sizeof(path), "%s/%s", dst, base);
			status |= copy(argv[i], path);
		} else {
			status |= copy(argv[i], dst);
		}
	}
	return status;
}
