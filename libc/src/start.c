/* SPDX-License-Identifier: BSD-2-Clause */
#include <stdint.h>
#include <err.h>
#include <stdlib.h>
#include <string.h>

#include "internal.h"

char **environ;

int main(int argc, char **argv, char **envp);
_Noreturn void __libc_start(uintptr_t *sp);

_Noreturn void __libc_start(uintptr_t *sp)
{
	int argc = (int)sp[0];
	char **argv = (char **)(sp + 1);
	char **envp = argv + argc + 1;

	environ = envp;
	if (argc > 0 && argv[0]) {
		const char *slash = strrchr(argv[0], '/');
		__progname = slash ? slash + 1 : argv[0];
	}
	exit(main(argc, argv, envp));
}
