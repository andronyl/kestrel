/* SPDX-License-Identifier: BSD-2-Clause */
/* chmod - change file modes, numeric or symbolic ("u+x,go-w") */
#include <dirent.h>
#include <err.h>
#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static bool recursive;

/* Apply a symbolic mode expression to mode; returns false if invalid. */
static bool apply_symbolic(const char *expr, mode_t *mode, bool is_dir)
{
	mode_t mask = umask(0);
	umask(mask);

	for (const char *p = expr; *p;) {
		mode_t who = 0;
		for (;; p++) {
			if (*p == 'u') who |= S_ISUID | S_IRWXU;
			else if (*p == 'g') who |= S_ISGID | S_IRWXG;
			else if (*p == 'o') who |= S_IRWXO;
			else if (*p == 'a') who |= 07777;
			else break;
		}
		bool implicit = who == 0;
		if (implicit)
			who = 07777;

		do {
			char op = *p++;
			if (op != '+' && op != '-' && op != '=')
				return false;
			mode_t perm = 0;
			for (; *p && *p != ',' && !strchr("+-=", *p); p++) {
				switch (*p) {
				case 'r': perm |= S_IRUSR | S_IRGRP | S_IROTH; break;
				case 'w': perm |= S_IWUSR | S_IWGRP | S_IWOTH; break;
				case 'x': perm |= S_IXUSR | S_IXGRP | S_IXOTH; break;
				case 'X':
					if (is_dir || (*mode & 0111))
						perm |= 0111;
					break;
				case 's': perm |= S_ISUID | S_ISGID; break;
				case 't': perm |= S_ISVTX; break;
				case 'u': perm |= (*mode & S_IRWXU) * 0111 / 0100; break;
				case 'g': perm |= (*mode & S_IRWXG) * 0111 / 010; break;
				case 'o': perm |= (*mode & S_IRWXO) * 0111; break;
				default: return false;
				}
			}
			perm &= who;
			/* Without a "who", the umask limits what is granted. */
			if (implicit && op != '-')
				perm &= ~mask;
			if (op == '+')
				*mode |= perm;
			else if (op == '-')
				*mode &= ~perm;
			else
				*mode = (*mode & ~who) | perm;
		} while (*p && *p != ',');
		if (*p == ',')
			p++;
	}
	return true;
}

static int change(const char *path, const char *spec)
{
	struct stat st;
	mode_t mode;
	char *end;
	int status = 0;

	if (stat(path, &st) < 0) {
		warn("%s", path);
		return 1;
	}
	mode = strtol(spec, &end, 8);
	if (*end) {
		mode = st.st_mode & 07777;
		if (!apply_symbolic(spec, &mode, S_ISDIR(st.st_mode)))
			errx(2, "invalid mode '%s'", spec);
	}
	if (chmod(path, mode) < 0) {
		warn("%s", path);
		status = 1;
	}

	if (recursive && S_ISDIR(st.st_mode)) {
		DIR *d = opendir(path);
		struct dirent *de;
		char child[PATH_MAX];
		if (!d) {
			warn("%s", path);
			return 1;
		}
		while ((de = readdir(d))) {
			if (strcmp(de->d_name, ".") == 0 ||
			    strcmp(de->d_name, "..") == 0)
				continue;
			snprintf(child, sizeof(child), "%s/%s", path, de->d_name);
			status |= change(child, spec);
		}
		closedir(d);
	}
	return status;
}

int main(int argc, char **argv)
{
	int i = 1, status = 0;

	if (i < argc && strcmp(argv[i], "-R") == 0) {
		recursive = true;
		i++;
	}
	if (argc - i < 2) {
		fprintf(stderr, "usage: chmod [-R] mode file...\n");
		return 2;
	}
	const char *spec = argv[i++];
	for (; i < argc; i++)
		status |= change(argv[i], spec);
	return status;
}
