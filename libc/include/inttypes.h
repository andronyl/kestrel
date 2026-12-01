/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _INTTYPES_H
#define _INTTYPES_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#include <stdint.h>

typedef struct {
	intmax_t	quot;
	intmax_t	rem;
} imaxdiv_t;

/* i386: 8, 16 and 32-bit values are int; 64-bit values are long long. */
#define __PRI32	""
#define __PRI64	"ll"

#define PRId8	"d"
#define PRId16	"d"
#define PRId32	"d"
#define PRId64	__PRI64 "d"
#define PRIi8	"i"
#define PRIi16	"i"
#define PRIi32	"i"
#define PRIi64	__PRI64 "i"
#define PRIo8	"o"
#define PRIo16	"o"
#define PRIo32	"o"
#define PRIo64	__PRI64 "o"
#define PRIu8	"u"
#define PRIu16	"u"
#define PRIu32	"u"
#define PRIu64	__PRI64 "u"
#define PRIx8	"x"
#define PRIx16	"x"
#define PRIx32	"x"
#define PRIx64	__PRI64 "x"
#define PRIX8	"X"
#define PRIX16	"X"
#define PRIX32	"X"
#define PRIX64	__PRI64 "X"
#define PRIdMAX	"lld"
#define PRIiMAX	"lli"
#define PRIoMAX	"llo"
#define PRIuMAX	"llu"
#define PRIxMAX	"llx"
#define PRIXMAX	"llX"
#define PRIdPTR	"d"
#define PRIiPTR	"i"
#define PRIoPTR	"o"
#define PRIuPTR	"u"
#define PRIxPTR	"x"
#define PRIXPTR	"X"
#define PRIdFAST32 "d"
#define PRIuFAST32 "u"
#define PRIdLEAST32 "d"
#define PRIuLEAST32 "u"

#define SCNd8	"hhd"
#define SCNd16	"hd"
#define SCNd32	"d"
#define SCNd64	__PRI64 "d"
#define SCNi8	"hhi"
#define SCNi16	"hi"
#define SCNi32	"i"
#define SCNi64	__PRI64 "i"
#define SCNo8	"hho"
#define SCNo16	"ho"
#define SCNo32	"o"
#define SCNo64	__PRI64 "o"
#define SCNu8	"hhu"
#define SCNu16	"hu"
#define SCNu32	"u"
#define SCNu64	__PRI64 "u"
#define SCNx8	"hhx"
#define SCNx16	"hx"
#define SCNx32	"x"
#define SCNx64	__PRI64 "x"
#define SCNdMAX	"lld"
#define SCNiMAX	"lli"
#define SCNuMAX	"llu"
#define SCNxMAX	"llx"
#define SCNdPTR	"d"
#define SCNuPTR	"u"
#define SCNxPTR	"x"

intmax_t imaxabs(intmax_t i);
imaxdiv_t imaxdiv(intmax_t a, intmax_t b);
intmax_t strtoimax(const char *s, char **end, int base);
uintmax_t strtoumax(const char *s, char **end, int base);

__END_DECLS

#endif
