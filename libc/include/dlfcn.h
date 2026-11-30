/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * Dynamic loading.  Kestrel links everything statically, so there is
 * nothing to load: dlopen() always fails and dlerror() says why.
 */
#ifndef _DLFCN_H
#define _DLFCN_H

#define RTLD_LAZY	0x1
#define RTLD_NOW	0x2
#define RTLD_GLOBAL	0x100
#define RTLD_LOCAL	0
#define RTLD_DEFAULT	((void *)0)

void *dlopen(const char *path, int mode);
void *dlsym(void *restrict handle, const char *restrict name);
int dlclose(void *handle);
char *dlerror(void);

#endif
