/* SPDX-License-Identifier: BSD-2-Clause */
/* Non-standard allocator interfaces; the standard ones are in <stdlib.h>. */
#ifndef _MALLOC_H
#define _MALLOC_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#include <stdlib.h>

void *memalign(size_t align, size_t n);
size_t malloc_usable_size(void *p);

__END_DECLS

#endif
