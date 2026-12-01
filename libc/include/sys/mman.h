/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _SYS_MMAN_H
#define _SYS_MMAN_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#include <sys/types.h>
#include <abi/mman.h>

void *mmap(void *addr, size_t len, int prot, int flags, int fd, off_t off);
int munmap(void *addr, size_t len);
int mprotect(void *addr, size_t len, int prot);
int msync(void *addr, size_t len, int flags);
int madvise(void *addr, size_t len, int advice);
int posix_madvise(void *addr, size_t len, int advice);
int mlock(const void *addr, size_t len);
int munlock(const void *addr, size_t len);
int shm_open(const char *name, int oflag, mode_t mode);
int shm_unlink(const char *name);

__END_DECLS

#endif
