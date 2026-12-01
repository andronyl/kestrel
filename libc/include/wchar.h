/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * Wide characters.  wchar_t holds a Unicode code point.  Multibyte
 * strings are UTF-8 when LC_CTYPE is a UTF-8 locale (C.UTF-8), and
 * single bytes otherwise, as in the C locale.
 */
#ifndef _WCHAR_H
#define _WCHAR_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#ifndef __DEFINED_FILE
#define __DEFINED_FILE
typedef struct __FILE FILE;
#endif

#include <stdarg.h>
#include <stddef.h>

typedef __WINT_TYPE__ wint_t;

typedef struct {
	unsigned	__state;	/* bytes still expected << 24 | value */
} mbstate_t;

#define WEOF		((wint_t)-1)
#define WCHAR_MIN	(-2147483647 - 1)
#define WCHAR_MAX	2147483647

struct tm;

wint_t btowc(int c);
int wctob(wint_t c);
int mbsinit(const mbstate_t *ps);
size_t mbrlen(const char *restrict s, size_t n, mbstate_t *restrict ps);
size_t mbrtowc(wchar_t *restrict pwc, const char *restrict s, size_t n,
    mbstate_t *restrict ps);
size_t wcrtomb(char *restrict s, wchar_t wc, mbstate_t *restrict ps);
size_t mbsrtowcs(wchar_t *restrict dst, const char **restrict src,
    size_t len, mbstate_t *restrict ps);
size_t wcsrtombs(char *restrict dst, const wchar_t **restrict src,
    size_t len, mbstate_t *restrict ps);

size_t wcslen(const wchar_t *s);
wchar_t *wcscpy(wchar_t *restrict dst, const wchar_t *restrict src);
wchar_t *wcsncpy(wchar_t *restrict dst, const wchar_t *restrict src,
    size_t n);
wchar_t *wcscat(wchar_t *restrict dst, const wchar_t *restrict src);
int wcscmp(const wchar_t *a, const wchar_t *b);
int wcsncmp(const wchar_t *a, const wchar_t *b, size_t n);
int wcscoll(const wchar_t *a, const wchar_t *b);
wchar_t *wcschr(const wchar_t *s, wchar_t c);
wchar_t *wcsrchr(const wchar_t *s, wchar_t c);
wchar_t *wcsstr(const wchar_t *h, const wchar_t *n);
size_t wcsspn(const wchar_t *s, const wchar_t *accept);
size_t wcscspn(const wchar_t *s, const wchar_t *reject);
wchar_t *wcsdup(const wchar_t *s);
wchar_t *wmemcpy(wchar_t *restrict dst, const wchar_t *restrict src,
    size_t n);
wchar_t *wmemmove(wchar_t *dst, const wchar_t *src, size_t n);
wchar_t *wmemset(wchar_t *dst, wchar_t c, size_t n);
int wmemcmp(const wchar_t *a, const wchar_t *b, size_t n);
wchar_t *wmemchr(const wchar_t *s, wchar_t c, size_t n);
long wcstol(const wchar_t *restrict s, wchar_t **restrict end, int base);
unsigned long wcstoul(const wchar_t *restrict s, wchar_t **restrict end,
    int base);
long long wcstoll(const wchar_t *restrict s, wchar_t **restrict end,
    int base);
unsigned long long wcstoull(const wchar_t *restrict s,
    wchar_t **restrict end, int base);
double wcstod(const wchar_t *restrict s, wchar_t **restrict end);
float wcstof(const wchar_t *restrict s, wchar_t **restrict end);
long double wcstold(const wchar_t *restrict s, wchar_t **restrict end);
wchar_t *wcspbrk(const wchar_t *s, const wchar_t *accept);
wchar_t *wcsncat(wchar_t *restrict dst, const wchar_t *restrict src,
    size_t n);
size_t wcsnlen(const wchar_t *s, size_t max);
wchar_t *wcstok(wchar_t *restrict s, const wchar_t *restrict sep,
    wchar_t **restrict save);
size_t wcsxfrm(wchar_t *restrict dst, const wchar_t *restrict src, size_t n);
int swprintf(wchar_t *restrict s, size_t n, const wchar_t *restrict fmt, ...);
int vswprintf(wchar_t *restrict s, size_t n, const wchar_t *restrict fmt,
    __builtin_va_list ap);
int wcwidth(wchar_t c);
int wcswidth(const wchar_t *s, size_t n);

#include <bits/locale_t.h>
int wcscoll_l(const wchar_t *a, const wchar_t *b, locale_t loc);
size_t wcsxfrm_l(wchar_t *restrict dst, const wchar_t *restrict src,
    size_t n, locale_t loc);
size_t mbsnrtowcs(wchar_t *restrict dst, const char **restrict src,
    size_t nms, size_t len, mbstate_t *restrict ps);
size_t wcsnrtombs(char *restrict dst, const wchar_t **restrict src,
    size_t nwc, size_t len, mbstate_t *restrict ps);

wint_t fgetwc(FILE *f);
wint_t getwc(FILE *f);
wint_t getwchar(void);
wint_t ungetwc(wint_t wc, FILE *f);
wint_t fputwc(wchar_t wc, FILE *f);
wint_t putwc(wchar_t wc, FILE *f);
wint_t putwchar(wchar_t wc);
wchar_t *fgetws(wchar_t *restrict s, int n, FILE *restrict f);
int fputws(const wchar_t *restrict s, FILE *restrict f);
int fwide(FILE *f, int mode);

__END_DECLS

#endif
