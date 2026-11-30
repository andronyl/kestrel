/* SPDX-License-Identifier: BSD-2-Clause */
/* tee - duplicate standard input */
#include <err.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

int main(int argc, char **argv)
{
	int append = 0, status = 0, c;
	char buf[8192];
	ssize_t n;

	while ((c = getopt(argc, argv, "ai")) != -1) {
		if (c == 'a')
			append = 1;
		else if (c == 'i')
			signal(SIGINT, SIG_IGN);
		else
			return 2;
	}

	int nfd = argc - optind + 1;
	int *fds = calloc(nfd, sizeof(int));
	if (!fds)
		err(1, NULL);
	fds[0] = 1;
	for (int i = optind; i < argc; i++) {
		int fd = open(argv[i], O_WRONLY | O_CREAT |
		    (append ? O_APPEND : O_TRUNC), 0666);
		if (fd < 0) {
			warn("%s", argv[i]);
			status = 1;
		}
		fds[i - optind + 1] = fd;
	}

	while ((n = read(0, buf, sizeof(buf))) != 0) {
		if (n < 0) {
			if (errno == EINTR)
				continue;
			err(1, "read");
		}
		for (int i = 0; i < nfd; i++) {
			if (fds[i] < 0)
				continue;
			if (write(fds[i], buf, n) != n) {
				warn("write");
				status = 1;
				fds[i] = -1;
			}
		}
	}
	return status;
}
