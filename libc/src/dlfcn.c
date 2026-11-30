/* SPDX-License-Identifier: BSD-2-Clause */
#include <dlfcn.h>
#include <errno.h>
#include <net/if.h>
#include <stddef.h>

static const char *dl_error;

void *dlopen(const char *path, int mode)
{
	(void)path, (void)mode;
	dl_error = "dynamic loading is not supported (Kestrel is static-only)";
	return NULL;
}

void *dlsym(void *restrict handle, const char *restrict name)
{
	(void)handle, (void)name;
	dl_error = "dynamic loading is not supported (Kestrel is static-only)";
	return NULL;
}

int dlclose(void *handle)
{
	(void)handle;
	dl_error = "invalid handle";
	return -1;
}

char *dlerror(void)
{
	const char *e = dl_error;

	dl_error = NULL;
	return (char *)e;
}

unsigned if_nametoindex(const char *name)
{
	(void)name;
	errno = ENXIO;
	return 0;
}

char *if_indextoname(unsigned index, char *name)
{
	(void)index, (void)name;
	errno = ENXIO;
	return NULL;
}

/* An empty list: just the terminating entry. */
struct if_nameindex *if_nameindex(void)
{
	static struct if_nameindex none = { 0, NULL };

	return &none;
}

void if_freenameindex(struct if_nameindex *ptr)
{
	(void)ptr;
}
