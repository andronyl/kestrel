/* SPDX-License-Identifier: BSD-2-Clause */
#include <stdint.h>
#include <err.h>
#include <errno.h>
#include <sys/auxv.h>
#include <stdlib.h>
#include <string.h>

#include "internal.h"
#include "pthread_impl.h"

char **environ;
uintptr_t *__auxv;	/* for getauxval() */

typedef int (*main_fn)(int, char **, char **);
_Noreturn void __libc_start(uintptr_t *sp, main_fn main);
void __run_fini_array(void);

/*
 * Set by the dynamic linker, which has already set up TLS and run the
 * constructors of every module (the program's included) by the time
 * the program starts.
 */
int __libc_dynamic;
void (*__libc_fini_hook)(void);

/* Constructor and destructor tables of a static program. */
extern void (*const __preinit_array_start[])(void) __attribute__((weak));
extern void (*const __preinit_array_end[])(void) __attribute__((weak));
extern void (*const __init_array_start[])(void) __attribute__((weak));
extern void (*const __init_array_end[])(void) __attribute__((weak));
extern void (*const __fini_array_start[])(void) __attribute__((weak));
extern void (*const __fini_array_end[])(void) __attribute__((weak));

/* Run by exit(), after the atexit() handlers. */
void __run_fini_array(void)
{
	if (__libc_dynamic) {
		if (__libc_fini_hook)
			__libc_fini_hook();
		return;
	}
	size_t n = __fini_array_end - __fini_array_start;
	while (n-- > 0)
		__fini_array_start[n]();
}

_Noreturn void __libc_start(uintptr_t *sp, main_fn main)
{
	int argc = (int)sp[0];
	char **argv = (char **)(sp + 1);
	char **envp = argv + argc + 1;
	char **p = envp;

	environ = envp;
	while (*p)
		p++;
	__auxv = (uintptr_t *)(p + 1);
	if (argc > 0 && argv[0]) {
		const char *slash = strrchr(argv[0], '/');
		__progname = slash ? slash + 1 : argv[0];
	}
	if (!__libc_dynamic) {
		/* The thread pointer first: errno lives there. */
		__init_tls(__auxv);
		for (size_t i = 0; i < (size_t)(__preinit_array_end -
		    __preinit_array_start); i++)
			__preinit_array_start[i]();
		for (size_t i = 0; i < (size_t)(__init_array_end -
		    __init_array_start); i++)
			__init_array_start[i]();
	}
	exit(main(argc, argv, envp));
}

unsigned long getauxval(unsigned long type)
{
	for (uintptr_t *a = __auxv; a && a[0]; a += 2)
		if (a[0] == type)
			return a[1];
	errno = ENOENT;
	return 0;
}
