/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * Random bytes from the kernel's generator (/dev/urandom).  Note that
 * it is not cryptographically strong (see fs/devfs.c).
 */
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdlib.h>
#include <sys/random.h>
#include <unistd.h>

ssize_t getrandom(void *buf, size_t len, unsigned flags)
{
	int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
	ssize_t n;

	(void)flags;
	if (fd < 0)
		return -1;
	n = read(fd, buf, len);
	close(fd);
	return n;
}

int getentropy(void *buf, size_t len)
{
	if (len > 256) {
		errno = EIO;
		return -1;
	}
	return getrandom(buf, len, 0) == (ssize_t)len ? 0 : -1;
}

void arc4random_buf(void *buf, size_t len)
{
	char *p = buf;

	while (len) {
		size_t n = len > 256 ? 256 : len;
		if (getentropy(p, n) < 0)
			abort();	/* no source of randomness at all */
		p += n;
		len -= n;
	}
}

uint32_t arc4random(void)
{
	uint32_t v;

	arc4random_buf(&v, sizeof(v));
	return v;
}

/* Uniform in [0, bound): reject the values that would bias the result. */
uint32_t arc4random_uniform(uint32_t bound)
{
	uint32_t min, v;

	if (bound < 2)
		return 0;
	min = -bound % bound;
	do
		v = arc4random();
	while (v < min);
	return v % bound;
}
