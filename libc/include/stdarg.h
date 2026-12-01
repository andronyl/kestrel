/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _STDARG_H
#define _STDARG_H

#include <bits/cdefs.h>
__BEGIN_DECLS

typedef __builtin_va_list	va_list;

#define va_start(ap, last)	__builtin_va_start(ap, last)
#define va_arg(ap, type)	__builtin_va_arg(ap, type)
#define va_copy(dst, src)	__builtin_va_copy(dst, src)
#define va_end(ap)		__builtin_va_end(ap)

__END_DECLS

#endif
