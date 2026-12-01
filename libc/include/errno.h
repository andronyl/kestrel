/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _ERRNO_H
#define _ERRNO_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#include <abi/errno.h>

/* Each thread has its own errno, in its thread control block. */
int *__errno_location(void) __attribute__((const));
#define errno (*__errno_location())

__END_DECLS

#endif
