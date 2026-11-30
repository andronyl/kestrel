/* SPDX-License-Identifier: BSD-2-Clause */
/* clear - clear the terminal screen */
#include <unistd.h>

int main(void)
{
	static const char seq[] = "\033[H\033[2J";

	return write(1, seq, sizeof(seq) - 1) < 0;
}
