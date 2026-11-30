/* SPDX-License-Identifier: BSD-2-Clause */
/* sleep - suspend execution for an interval (fractions allowed) */
#include <err.h>
#include <errno.h>
#include <stdlib.h>
#include <time.h>

int main(int argc, char **argv)
{
	struct timespec ts, rem;
	char *end;
	double secs;

	if (argc != 2)
		errx(2, "usage: sleep seconds");
	secs = strtod(argv[1], &end);
	if (*end || secs < 0)
		errx(2, "invalid time interval '%s'", argv[1]);
	ts.tv_sec = (time_t)secs;
	ts.tv_nsec = (long)((secs - ts.tv_sec) * 1e9);
	ts.__reserved = 0;
	while (nanosleep(&ts, &rem) < 0) {
		if (errno != EINTR)
			err(1, "nanosleep");
		ts = rem;
	}
	return 0;
}
