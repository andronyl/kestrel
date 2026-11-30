/* SPDX-License-Identifier: BSD-2-Clause */
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdint.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#include "internal.h"

void *mmap(void *addr, size_t len, int prot, int flags, int fd, off_t off)
{
	long r;

	/* The kernel takes the offset in pages. */
	if (off < 0 || (off & 4095) || off / 4096 > UINT32_MAX) {
		errno = EINVAL;
		return MAP_FAILED;
	}
	r = __syscall6(SYS_mmap, (long)addr, (long)len, prot, flags, fd,
	    (long)(off / 4096));
	if ((unsigned long)r > -4096UL) {
		errno = -r;
		return MAP_FAILED;
	}
	return (void *)r;
}

int munmap(void *addr, size_t len) { return __SC2(munmap, addr, len); }

int mprotect(void *addr, size_t len, int prot)
{
	return __SC3(mprotect, addr, len, prot);
}

int msync(void *addr, size_t len, int flags)
{
	return __SC3(msync, addr, len, flags);
}

int madvise(void *addr, size_t len, int advice)
{
	return __SC3(madvise, addr, len, advice);
}

int posix_madvise(void *addr, size_t len, int advice)
{
	return madvise(addr, len, advice) < 0 ? errno : 0;
}

/* All memory is resident: there is no paging to lock against. */
int mlock(const void *addr, size_t len)
{
	(void)addr;
	(void)len;
	return 0;
}

int munlock(const void *addr, size_t len)
{
	(void)addr;
	(void)len;
	return 0;
}

/*
 * POSIX shared memory objects are files in /dev/shm, a directory of the
 * root tmpfs.  The name must be "/name", with no other slashes.
 */
static int shm_path(const char *name, char *buf)
{
	if (name[0] != '/' || !name[1] || strchr(name + 1, '/')) {
		errno = EINVAL;
		return -1;
	}
	if (strlen(name) + sizeof("/dev/shm") > PATH_MAX) {
		errno = ENAMETOOLONG;
		return -1;
	}
	strcpy(buf, "/dev/shm");
	strcat(buf, name);
	return 0;
}

int shm_open(const char *name, int oflag, mode_t mode)
{
	char path[PATH_MAX];

	if (shm_path(name, path) < 0)
		return -1;
	return open(path, oflag | O_CLOEXEC | O_NOFOLLOW, mode);
}

int shm_unlink(const char *name)
{
	char path[PATH_MAX];

	if (shm_path(name, path) < 0)
		return -1;
	return unlink(path);
}
