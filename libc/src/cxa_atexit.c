/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * __cxa_atexit and __cxa_finalize: how C++ static objects get their
 * destructors run.  Each registration records the module (__dso_handle)
 * it came from.  The rest of the C++ ABI is libc++abi's.
 */
#include <stdlib.h>

#include "internal.h"
#include "pthread_impl.h"

struct dtor {
	void	(*fn)(void *);
	void	*arg;
	void	*dso;
	struct dtor *next;
};

static struct dtor *dtors;
static volatile int dtor_lock;

int __cxa_atexit(void (*fn)(void *), void *arg, void *dso)
{
	struct dtor *d = malloc(sizeof(*d));

	if (!d)
		return -1;
	d->fn = fn;
	d->arg = arg;
	d->dso = dso;
	__lock(&dtor_lock);
	d->next = dtors;
	dtors = d;
	__unlock(&dtor_lock);
	return 0;
}

/* Run the destructors of one module, or (dso NULL) of all, newest first. */
void __cxa_finalize(void *dso)
{
	struct dtor **pp = &dtors, *d;

	__lock(&dtor_lock);
	while ((d = *pp)) {
		if (dso && d->dso != dso) {
			pp = &d->next;
			continue;
		}
		*pp = d->next;
		__unlock(&dtor_lock);
		d->fn(d->arg);
		free(d);
		__lock(&dtor_lock);
		pp = &dtors;
	}
	__unlock(&dtor_lock);
}
