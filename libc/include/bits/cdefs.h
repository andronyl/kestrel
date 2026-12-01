/* SPDX-License-Identifier: BSD-2-Clause */
/* Make the C library's headers usable from C++ as well as C. */
#ifndef _BITS_CDEFS_H
#define _BITS_CDEFS_H

#ifdef __cplusplus
#define __BEGIN_DECLS	extern "C" {
#define __END_DECLS	}
/* C99's restrict and C11's _Noreturn, spelled as C++ compilers take them. */
#ifndef restrict
#define restrict	__restrict
#endif
#ifndef _Noreturn
#define _Noreturn	[[noreturn]]
#endif
#else
#define __BEGIN_DECLS
#define __END_DECLS
#endif

#endif
