/* SPDX-License-Identifier: BSD-2-Clause */
/* yes - repeatedly output a line */
#include <stdio.h>

int main(int argc, char **argv)
{
	for (;;) {
		if (argc > 1) {
			for (int i = 1; i < argc; i++)
				printf("%s%c", argv[i], i + 1 < argc ? ' ' : '\n');
		} else {
			puts("y");
		}
		if (ferror(stdout))
			return 1;
	}
}
