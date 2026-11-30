/* SPDX-License-Identifier: BSD-2-Clause */
/* uname - print system information */
#include <err.h>
#include <stdio.h>
#include <sys/utsname.h>
#include <unistd.h>

int main(int argc, char **argv)
{
	struct utsname u;
	unsigned flags = 0;
	int c;

	enum { S = 1, N = 2, R = 4, V = 8, M = 16 };
	while ((c = getopt(argc, argv, "amnrsv")) != -1) {
		switch (c) {
		case 'a': flags |= S | N | R | V | M; break;
		case 's': flags |= S; break;
		case 'n': flags |= N; break;
		case 'r': flags |= R; break;
		case 'v': flags |= V; break;
		case 'm': flags |= M; break;
		default:
			fprintf(stderr, "usage: uname [-amnrsv]\n");
			return 2;
		}
	}
	if (!flags)
		flags = S;
	if (uname(&u) < 0)
		err(1, "uname");

	const char *fields[] = { u.sysname, u.nodename, u.release, u.version,
	    u.machine };
	const char *sep = "";
	for (int i = 0; i < 5; i++) {
		if (flags & (1u << i)) {
			printf("%s%s", sep, fields[i]);
			sep = " ";
		}
	}
	putchar('\n');
	return 0;
}
