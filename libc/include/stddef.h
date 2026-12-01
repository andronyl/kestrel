/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _STDDEF_H
#define _STDDEF_H

#include <bits/cdefs.h>
__BEGIN_DECLS

typedef __SIZE_TYPE__		size_t;
typedef __PTRDIFF_TYPE__	ptrdiff_t;
#ifndef __cplusplus
typedef __WCHAR_TYPE__		wchar_t;
#endif
typedef struct { long long __ll; long double __ld; } max_align_t;

#ifdef __cplusplus
#define NULL	__null
#else
#define NULL	((void *)0)
#endif
#define offsetof(t, m)		__builtin_offsetof(t, m)

__END_DECLS

#endif
