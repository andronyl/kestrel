/* SPDX-License-Identifier: BSD-2-Clause */
#include <assert.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#include "internal.h"

#define ATEXIT_MAX	32

static void (*handlers[ATEXIT_MAX])(void);
static int nhandlers;

int atexit(void (*fn)(void))
{
	if (nhandlers == ATEXIT_MAX)
		return -1;
	handlers[nhandlers++] = fn;
	return 0;
}

void __run_atexit(void)
{
	while (nhandlers > 0)
		handlers[--nhandlers]();
}

void __run_fini_array(void);

_Noreturn void exit(int status)
{
	__run_atexit();
	__cxa_finalize(0);	/* C++ static destructors */
	__run_fini_array();
	__stdio_exit();
	_exit(status);
}

_Noreturn void abort(void)
{
	sigset_t set;
	struct sigaction sa = { .sa_handler = SIG_DFL };

	sigemptyset(&set);
	sigaddset(&set, SIGABRT);
	sigprocmask(SIG_UNBLOCK, &set, NULL);
	raise(SIGABRT);

	/* A handler returned: force the default action. */
	sigaction(SIGABRT, &sa, NULL);
	raise(SIGABRT);
	_exit(127);
}

_Noreturn void __assert_fail(const char *expr, const char *file, int line,
    const char *func)
{
	fprintf(stderr, "Assertion failed: %s (%s: %s: %d)\n", expr, file,
	    func, line);
	abort();
}
