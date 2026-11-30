/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * Dynamic linking: a program linked against libc.so and a library of its
 * own (/test/lib/libdyn.so), loading another with dlopen().  The build
 * links this one dynamically; every other test program is static.
 */
#include <dlfcn.h>
#include <link.h>
#include <pthread.h>
#include <stdlib.h>
#include <unistd.h>

#include "test.h"

extern int dyn_counter, dyn_constructed;
extern __thread int dyn_tls;
int dyn_add(int n);
int dyn_tls_bump(void);
int (*dyn_func_ptr(void))(int);
const char *dyn_getenv(const char *name);
void dyn_set_errno(int e);

static __thread int own_tls = 1;

static void *tls_thread(void *arg)
{
	(void)arg;
	int ok = dyn_tls_bump() == 101 && dyn_tls == 101 && own_tls == 1;
	return (void *)(intptr_t)ok;
}

static int count_objects(struct dl_phdr_info *info, size_t size, void *data)
{
	(void)info, (void)size;
	(*(int *)data)++;
	return 0;
}

static void *plugin_thread(void *fn)
{
	int (*bump)(void) = (int (*)(void))fn;
	return (void *)(intptr_t)bump();
}

int main(void)
{
	void *r;
	pthread_t t;

	CHECK(dyn_constructed == 1, "the library's constructor ran first");
	CHECK(dyn_add(2) == 7 && dyn_counter == 7,
	    "calls and data across the program and the library");
	dyn_counter = 100;
	CHECK(dyn_add(1) == 101, "the program's copy of a variable is the one");
	CHECK(dyn_func_ptr() == dyn_add,
	    "a function has one address everywhere");
	setenv("KESTREL_DYN", "yes", 1);
	CHECK(dyn_getenv("KESTREL_DYN") &&
	    dyn_getenv("KESTREL_DYN")[0] == 'y', "the library sees environ");
	dyn_set_errno(ERANGE);
	CHECK(errno == ERANGE, "errno is shared with the library");

	dyn_tls_bump();
	own_tls = 50;
	pthread_create(&t, NULL, tls_thread, NULL);
	pthread_join(t, &r);
	CHECK(r == (void *)1 && dyn_tls == 101 && own_tls == 50,
	    "TLS of the library and program is per thread");

	void *h = dlopen("/test/lib/libplugin.so", RTLD_NOW);
	CHECK(h != NULL, "dlopen: %s", h ? "ok" : dlerror());
	int (*answer)(void) = h ? (int (*)(void))dlsym(h, "plugin_answer") : 0;
	int *value = h ? dlsym(h, "plugin_value") : 0;
	CHECK(answer && answer() == 42 && value && *value == 41,
	    "dlsym finds functions and data; constructors ran");
	CHECK(dlsym(h, "no_such_symbol") == NULL && dlerror() != NULL,
	    "dlsym of a missing symbol fails with a message");
	CHECK(dlsym(RTLD_DEFAULT, "printf") != NULL,
	    "RTLD_DEFAULT searches everything");
	int (*bump)(void) = h ? (int (*)(void))dlsym(h, "plugin_tls_bump") : 0;
	if (bump) {
		bump();
		bump();
		pthread_create(&t, NULL, plugin_thread, (void *)bump);
		pthread_join(t, &r);
	}
	CHECK(bump && r == (void *)8 && bump() == 10,
	    "TLS in a dlopen()ed library is per thread");
	CHECK(dlopen("/test/lib/libnone.so", RTLD_NOW) == NULL &&
	    dlerror() != NULL, "dlopen of a missing file fails");

	Dl_info info;
	CHECK(answer && dladdr((void *)answer, &info) && info.dli_sname &&
	    !strcmp(info.dli_sname, "plugin_answer") && strstr(info.dli_fname,
	    "libplugin.so"), "dladdr names a symbol and its file");
	int n = 0;
	dl_iterate_phdr(count_objects, &n);
	CHECK(n == 4, "dl_iterate_phdr sees the program and three libraries");
	return DONE();
}
