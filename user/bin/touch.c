/* SPDX-License-Identifier: BSD-2-Clause */
/* touch - change file access and modification times */
#include <err.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdio.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

int main(int argc, char **argv)
{
	bool atime = false, mtime = false, create = true;
	struct timespec ts[2] = { { 0, UTIME_NOW, 0 }, { 0, UTIME_NOW, 0 } };
	int status = 0, c;

	while ((c = getopt(argc, argv, "acmr:")) != -1) {
		switch (c) {
		case 'a': atime = true; break;
		case 'c': create = false; break;
		case 'm': mtime = true; break;
		case 'r': {
			struct stat st;
			if (stat(optarg, &st) < 0)
				err(1, "%s", optarg);
			ts[0] = st.st_atim;
			ts[1] = st.st_mtim;
			break;
		}
		default:
			fprintf(stderr, "usage: touch [-acm] [-r ref] file...\n");
			return 2;
		}
	}
	if (atime && !mtime)
		ts[1].tv_nsec = UTIME_OMIT;
	if (mtime && !atime)
		ts[0].tv_nsec = UTIME_OMIT;

	for (int i = optind; i < argc; i++) {
		if (access(argv[i], F_OK) < 0) {
			if (!create)
				continue;
			int fd = open(argv[i], O_WRONLY | O_CREAT, 0666);
			if (fd < 0) {
				warn("%s", argv[i]);
				status = 1;
				continue;
			}
			close(fd);
		}
		if (utimensat(AT_FDCWD, argv[i], ts, 0) < 0) {
			warn("%s", argv[i]);
			status = 1;
		}
	}
	return status;
}
