/* SPDX-License-Identifier: BSD-2-Clause */
/* A shared library that the "dynamic" test program links against. */
#include <errno.h>
#include <stdlib.h>

int dyn_add(int n);
int dyn_tls_bump(void);
int (*dyn_func_ptr(void))(int);
const char *dyn_getenv(const char *name);
void dyn_set_errno(int e);

int dyn_counter = 5;
int dyn_constructed;
__thread int dyn_tls = 100;

static void __attribute__((constructor)) setup(void)
{
	dyn_constructed++;
}

int dyn_add(int n)
{
	dyn_counter += n;
	return dyn_counter;
}

int dyn_tls_bump(void)
{
	return ++dyn_tls;
}

int (*dyn_func_ptr(void))(int)
{
	return dyn_add;
}

const char *dyn_getenv(const char *name)
{
	return getenv(name);
}

void dyn_set_errno(int e)
{
	errno = e;
}
