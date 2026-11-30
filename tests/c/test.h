/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * Minimal TAP-style test helpers.  Each check prints "ok N - what" or
 * "not ok N - what (details)"; main() returns non-zero if any failed.
 */
#ifndef TEST_H
#define TEST_H

#include <errno.h>
#include <stdio.h>
#include <string.h>

static int t_count, t_failed;

#define CHECK(cond, ...)						\
	do {								\
		int t_ok_ = !!(cond);					\
		int t_errno_ = errno;					\
		t_count++;						\
		printf("%s %d - ", t_ok_ ? "ok" : "not ok", t_count);	\
		printf(__VA_ARGS__);					\
		if (!t_ok_) {						\
			t_failed++;					\
			printf(" (%s:%d: %s; errno %s)", __FILE__,	\
			    __LINE__, #cond, strerror(t_errno_));	\
		}							\
		putchar('\n');						\
		fflush(stdout);						\
	} while (0)

#define CHECK_STR(got, want, what)					\
	do {								\
		const char *g_ = (got), *w_ = (want);			\
		CHECK(g_ && strcmp(g_, w_) == 0, "%s: got \"%s\"",	\
		    what, g_ ? g_ : "(null)");				\
	} while (0)

#define DONE()	(t_failed ? 1 : 0)

#endif
