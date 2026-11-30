/* SPDX-License-Identifier: BSD-2-Clause */
/* ls - list directory contents */
#include <dirent.h>
#include <err.h>
#include <errno.h>
#include <grp.h>
#include <limits.h>
#include <pwd.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

struct entry {
	char		*name;
	char		*path;
	struct stat	st;
};

static bool opt_all, opt_almost_all, opt_long, opt_one, opt_dir, opt_classify;
static bool opt_inode, opt_recursive, opt_reverse, opt_time, opt_numeric;
static bool opt_size_sort, opt_nosort;
static int status;

static int compare(const void *a, const void *b)
{
	const struct entry *x = a, *y = b;
	int r = 0;

	if (opt_time) {
		if (x->st.st_mtime != y->st.st_mtime)
			r = x->st.st_mtime > y->st.st_mtime ? -1 : 1;
	} else if (opt_size_sort) {
		if (x->st.st_size != y->st.st_size)
			r = x->st.st_size > y->st.st_size ? -1 : 1;
	}
	if (r == 0)
		r = strcoll(x->name, y->name);
	return opt_reverse ? -r : r;
}

static char type_char(mode_t m)
{
	if (S_ISDIR(m)) return 'd';
	if (S_ISCHR(m)) return 'c';
	if (S_ISBLK(m)) return 'b';
	if (S_ISFIFO(m)) return 'p';
	if (S_ISLNK(m)) return 'l';
	if (S_ISSOCK(m)) return 's';
	return '-';
}

static void mode_string(mode_t m, char *s)
{
	static const char rwx[] = "rwxrwxrwx";

	s[0] = type_char(m);
	for (int i = 0; i < 9; i++)
		s[i + 1] = (m & (0400 >> i)) ? rwx[i] : '-';
	if (m & S_ISUID)
		s[3] = (m & S_IXUSR) ? 's' : 'S';
	if (m & S_ISGID)
		s[6] = (m & S_IXGRP) ? 's' : 'S';
	if (m & S_ISVTX)
		s[9] = (m & S_IXOTH) ? 't' : 'T';
	s[10] = '\0';
}

static const char *suffix(mode_t m)
{
	if (!opt_classify)
		return "";
	if (S_ISDIR(m)) return "/";
	if (S_ISLNK(m)) return "@";
	if (S_ISFIFO(m)) return "|";
	if (S_ISSOCK(m)) return "=";
	if (m & (S_IXUSR | S_IXGRP | S_IXOTH)) return "*";
	return "";
}

static void print_long(const struct entry *e)
{
	char mode[11], when[32], owner[32], group[32];
	struct tm tm;
	time_t now = time(NULL);
	struct passwd *pw = opt_numeric ? NULL : getpwuid(e->st.st_uid);
	struct group *gr = opt_numeric ? NULL : getgrgid(e->st.st_gid);

	mode_string(e->st.st_mode, mode);
	localtime_r(&e->st.st_mtime, &tm);
	/* Older than six months, or in the future: show the year. */
	if (e->st.st_mtime > now || now - e->st.st_mtime > 180L * 86400)
		strftime(when, sizeof(when), "%b %e  %Y", &tm);
	else
		strftime(when, sizeof(when), "%b %e %H:%M", &tm);

	if (pw)
		snprintf(owner, sizeof(owner), "%s", pw->pw_name);
	else
		snprintf(owner, sizeof(owner), "%u", (unsigned)e->st.st_uid);
	if (gr)
		snprintf(group, sizeof(group), "%s", gr->gr_name);
	else
		snprintf(group, sizeof(group), "%u", (unsigned)e->st.st_gid);

	if (opt_inode)
		printf("%6u ", (unsigned)e->st.st_ino);
	printf("%s %2u %-8s %-8s ", mode, (unsigned)e->st.st_nlink, owner,
	    group);
	if (S_ISCHR(e->st.st_mode) || S_ISBLK(e->st.st_mode))
		printf("%3u, %3u ", (unsigned)(e->st.st_rdev >> 8),
		    (unsigned)(e->st.st_rdev & 0xff));
	else
		printf("%8lld ", (long long)e->st.st_size);
	printf("%s %s%s", when, e->name, suffix(e->st.st_mode));
	if (S_ISLNK(e->st.st_mode)) {
		char target[PATH_MAX];
		ssize_t n = readlink(e->path, target, sizeof(target) - 1);
		if (n >= 0) {
			target[n] = '\0';
			printf(" -> %s", target);
		}
	}
	putchar('\n');
}

static void print_entries(struct entry *v, size_t n)
{
	if (!opt_nosort)
		qsort(v, n, sizeof(*v), compare);

	if (opt_long || opt_one || !isatty(1)) {
		for (size_t i = 0; i < n; i++) {
			if (opt_long) {
				print_long(&v[i]);
			} else {
				if (opt_inode)
					printf("%6u ", (unsigned)v[i].st.st_ino);
				printf("%s%s\n", v[i].name,
				    suffix(v[i].st.st_mode));
			}
		}
		return;
	}

	/* Columns, filled top to bottom. */
	struct winsize ws;
	int width = 80;
	size_t maxlen = 1;
	if (ioctl(1, TIOCGWINSZ, &ws) == 0 && ws.ws_col)
		width = ws.ws_col;
	for (size_t i = 0; i < n; i++) {
		size_t len = strlen(v[i].name) + strlen(suffix(v[i].st.st_mode));
		if (opt_inode)
			len += 7;
		if (len > maxlen)
			maxlen = len;
	}
	size_t colw = maxlen + 2;
	size_t cols = width / colw ? width / colw : 1;
	size_t rows = (n + cols - 1) / cols;
	for (size_t r = 0; r < rows; r++) {
		for (size_t c = 0; c < cols; c++) {
			size_t i = c * rows + r;
			if (i >= n)
				break;
			int len = 0;
			if (opt_inode)
				len += printf("%6u ", (unsigned)v[i].st.st_ino);
			len += printf("%s%s", v[i].name, suffix(v[i].st.st_mode));
			if (c + 1 < cols && i + rows < n)
				printf("%*s", (int)(colw - len), "");
		}
		putchar('\n');
	}
}

static void free_entries(struct entry *v, size_t n)
{
	for (size_t i = 0; i < n; i++) {
		free(v[i].name);
		free(v[i].path);
	}
	free(v);
}

static void list_dir(const char *path, bool header)
{
	DIR *d = opendir(path);
	struct dirent *de;
	struct entry *v = NULL;
	size_t n = 0, cap = 0;
	long long blocks = 0;

	if (!d) {
		warn("%s", path);
		status = 1;
		return;
	}
	if (header)
		printf("%s:\n", path);

	while ((de = readdir(d))) {
		if (de->d_name[0] == '.') {
			bool dots = strcmp(de->d_name, ".") == 0 ||
			    strcmp(de->d_name, "..") == 0;
			if (!opt_all && !(opt_almost_all && !dots))
				continue;
		}
		if (n == cap) {
			cap = cap ? cap * 2 : 32;
			v = realloc(v, cap * sizeof(*v));
			if (!v)
				err(1, NULL);
		}
		size_t len = strlen(path) + strlen(de->d_name) + 2;
		v[n].name = strdup(de->d_name);
		v[n].path = malloc(len);
		if (!v[n].name || !v[n].path)
			err(1, NULL);
		snprintf(v[n].path, len, "%s%s%s", path,
		    path[strlen(path) - 1] == '/' ? "" : "/", de->d_name);
		if (lstat(v[n].path, &v[n].st) < 0) {
			warn("%s", v[n].path);
			free(v[n].name);
			free(v[n].path);
			status = 1;
			continue;
		}
		blocks += v[n].st.st_blocks;
		n++;
	}
	closedir(d);

	if (opt_long)
		printf("total %lld\n", blocks / 2);
	print_entries(v, n);

	if (opt_recursive) {
		qsort(v, n, sizeof(*v), compare);
		for (size_t i = 0; i < n; i++) {
			if (!S_ISDIR(v[i].st.st_mode) ||
			    strcmp(v[i].name, ".") == 0 ||
			    strcmp(v[i].name, "..") == 0)
				continue;
			putchar('\n');
			list_dir(v[i].path, true);
		}
	}
	free_entries(v, n);
}

int main(int argc, char **argv)
{
	int c;

	while ((c = getopt(argc, argv, "1aAdFilnRrStf")) != -1) {
		switch (c) {
		case '1': opt_one = true; break;
		case 'a': opt_all = true; break;
		case 'A': opt_almost_all = true; break;
		case 'd': opt_dir = true; break;
		case 'F': opt_classify = true; break;
		case 'i': opt_inode = true; break;
		case 'l': opt_long = true; break;
		case 'n': opt_long = opt_numeric = true; break;
		case 'R': opt_recursive = true; break;
		case 'r': opt_reverse = true; break;
		case 'S': opt_size_sort = true; break;
		case 't': opt_time = true; break;
		case 'f': opt_nosort = opt_all = true; break;
		default:
			fprintf(stderr, "usage: ls [-1aAdFilnRrSt] [file...]\n");
			return 2;
		}
	}
	argc -= optind;
	argv += optind;

	char *dot[] = { ".", NULL };
	if (argc == 0) {
		argv = dot;
		argc = 1;
	}

	/* Files first, then directories, as POSIX specifies. */
	struct entry *files = calloc(argc, sizeof(*files));
	char **dirs = calloc(argc, sizeof(*dirs));
	size_t nfiles = 0, ndirs = 0;
	if (!files || !dirs)
		err(1, NULL);

	for (int i = 0; i < argc; i++) {
		struct stat st;
		int r = opt_long || opt_dir ? lstat(argv[i], &st) :
		    stat(argv[i], &st);
		if (r < 0 && errno == ENOENT)
			r = lstat(argv[i], &st);
		if (r < 0) {
			warn("%s", argv[i]);
			status = 1;
			continue;
		}
		if (S_ISDIR(st.st_mode) && !opt_dir) {
			dirs[ndirs++] = argv[i];
		} else {
			files[nfiles].name = strdup(argv[i]);
			files[nfiles].path = strdup(argv[i]);
			files[nfiles].st = st;
			nfiles++;
		}
	}

	print_entries(files, nfiles);
	for (size_t i = 0; i < ndirs; i++) {
		if (nfiles || i)
			putchar('\n');
		list_dir(dirs[i], nfiles + ndirs > 1 || opt_recursive);
	}
	free_entries(files, nfiles);
	free(dirs);
	return status;
}
