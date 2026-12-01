/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _ALLOCA_H
#define _ALLOCA_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#include <stddef.h>

#define alloca(n)	__builtin_alloca(n)

__END_DECLS

#endif
