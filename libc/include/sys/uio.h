/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _SYS_UIO_H
#define _SYS_UIO_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#include <limits.h>
#include <sys/types.h>
#include <abi/socket.h>

struct iovec {
	void	*iov_base;
	size_t	iov_len;
};

#define UIO_MAXIOV	IOV_MAX

ssize_t readv(int fd, const struct iovec *iov, int n);
ssize_t writev(int fd, const struct iovec *iov, int n);

__END_DECLS

#endif
