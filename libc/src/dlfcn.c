/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * Dynamic loading in a statically linked program: there is no dynamic
 * linker, so dlopen() fails.  dl_iterate_phdr() and dladdr() still
 * describe the program itself.  libc.so replaces all of this with the
 * real thing (ldso/dynlink.c).
 */
#include <dlfcn.h>
#include <link.h>
#include <stddef.h>

static const char *dl_error;
extern const Elf32_Phdr *__static_phdr;
extern unsigned __static_phnum;

void *dlopen(const char *path, int mode)
{
	(void)mode;
	if (!path)
		return (void *)&dl_error;	/* the program: has no symbols */
	dl_error = "dynamic loading is not available in a static program";
	return NULL;
}

void *dlsym(void *restrict handle, const char *restrict name)
{
	(void)handle, (void)name;
	dl_error = "symbol lookup is not available in a static program";
	return NULL;
}

int dlclose(void *handle)
{
	(void)handle;
	return 0;
}

char *dlerror(void)
{
	const char *e = dl_error;

	dl_error = NULL;
	return (char *)e;
}

int dladdr(const void *addr, Dl_info *info)
{
	(void)addr, (void)info;
	return 0;
}

int dl_iterate_phdr(int (*cb)(struct dl_phdr_info *, size_t, void *),
    void *data)
{
	struct dl_phdr_info info = {
		.dlpi_addr = 0,
		.dlpi_name = "",
		.dlpi_phdr = __static_phdr,
		.dlpi_phnum = __static_phnum,
	};

	return __static_phdr ? cb(&info, sizeof(info), data) : 0;
}
