/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * Dynamic loading.  In a dynamically linked program libc.so is the
 * dynamic linker and provides all of this; a statically linked program
 * can load nothing, and dlopen() fails saying so.
 */
#ifndef _DLFCN_H
#define _DLFCN_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#define RTLD_LAZY	0x1
#define RTLD_NOW	0x2
#define RTLD_NOLOAD	0x4
#define RTLD_NODELETE	0x1000
#define RTLD_GLOBAL	0x100
#define RTLD_LOCAL	0
#define RTLD_DEFAULT	((void *)0)
#define RTLD_NEXT	((void *)-1)

typedef struct {
	const char	*dli_fname;	/* file containing the address */
	void		*dli_fbase;	/* where it is loaded */
	const char	*dli_sname;	/* nearest symbol, or NULL */
	void		*dli_saddr;	/* its address */
} Dl_info;

void *dlopen(const char *path, int mode);
void *dlsym(void *restrict handle, const char *restrict name);
int dlclose(void *handle);
char *dlerror(void);
int dladdr(const void *addr, Dl_info *info);

__END_DECLS

#endif
