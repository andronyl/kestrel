/* SPDX-License-Identifier: BSD-2-Clause */
/* date - write the date and time */
#include <err.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

int main(int argc, char **argv)
{
	const char *fmt = "%a %b %e %H:%M:%S %Z %Y";
	char buf[256];
	struct tm tm;
	time_t now = time(NULL);
	int i = 1;

	if (i < argc && strcmp(argv[i], "-u") == 0)
		i++;
	if (i < argc && argv[i][0] == '+')
		fmt = argv[i++] + 1;
	if (i < argc)
		errx(2, "setting the date is not supported");

	gmtime_r(&now, &tm);
	if (strftime(buf, sizeof(buf), fmt, &tm) == 0 && *fmt)
		errx(1, "format too long");
	puts(buf);
	return 0;
}
