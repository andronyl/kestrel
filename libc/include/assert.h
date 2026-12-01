/* SPDX-License-Identifier: BSD-2-Clause */
/* Deliberately no include guard: NDEBUG may change between inclusions. */
#undef assert

#ifdef NDEBUG
#define assert(e)	((void)0)
#else
#include <bits/cdefs.h>
__BEGIN_DECLS
_Noreturn void __assert_fail(const char *expr, const char *file, int line,
    const char *func);
__END_DECLS
#define assert(e)	((e) ? (void)0 : __assert_fail(#e, __FILE__, __LINE__, __func__))
#endif

#if !defined(static_assert) && !defined(__cplusplus)
#define static_assert	_Static_assert
#endif
