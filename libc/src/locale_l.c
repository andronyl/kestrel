/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * The POSIX 2008 functions that take a locale argument.  Kestrel's
 * locales (C and C.UTF-8) classify, convert and collate characters the
 * same way, so each is its locale-less counterpart.
 */
#include <ctype.h>
#include <locale.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <wchar.h>
#include <wctype.h>

int isalnum_l(int c, locale_t loc)
{
	(void)loc;
	return isalnum(c);
}

int isalpha_l(int c, locale_t loc)
{
	(void)loc;
	return isalpha(c);
}

int isblank_l(int c, locale_t loc)
{
	(void)loc;
	return isblank(c);
}

int iscntrl_l(int c, locale_t loc)
{
	(void)loc;
	return iscntrl(c);
}

int isdigit_l(int c, locale_t loc)
{
	(void)loc;
	return isdigit(c);
}

int isgraph_l(int c, locale_t loc)
{
	(void)loc;
	return isgraph(c);
}

int islower_l(int c, locale_t loc)
{
	(void)loc;
	return islower(c);
}

int isprint_l(int c, locale_t loc)
{
	(void)loc;
	return isprint(c);
}

int ispunct_l(int c, locale_t loc)
{
	(void)loc;
	return ispunct(c);
}

int isspace_l(int c, locale_t loc)
{
	(void)loc;
	return isspace(c);
}

int isupper_l(int c, locale_t loc)
{
	(void)loc;
	return isupper(c);
}

int isxdigit_l(int c, locale_t loc)
{
	(void)loc;
	return isxdigit(c);
}

int tolower_l(int c, locale_t loc)
{
	(void)loc;
	return tolower(c);
}

int toupper_l(int c, locale_t loc)
{
	(void)loc;
	return toupper(c);
}

int iswalnum_l(wint_t c, locale_t loc)
{
	(void)loc;
	return iswalnum(c);
}

int iswalpha_l(wint_t c, locale_t loc)
{
	(void)loc;
	return iswalpha(c);
}

int iswblank_l(wint_t c, locale_t loc)
{
	(void)loc;
	return iswblank(c);
}

int iswcntrl_l(wint_t c, locale_t loc)
{
	(void)loc;
	return iswcntrl(c);
}

int iswdigit_l(wint_t c, locale_t loc)
{
	(void)loc;
	return iswdigit(c);
}

int iswgraph_l(wint_t c, locale_t loc)
{
	(void)loc;
	return iswgraph(c);
}

int iswlower_l(wint_t c, locale_t loc)
{
	(void)loc;
	return iswlower(c);
}

int iswprint_l(wint_t c, locale_t loc)
{
	(void)loc;
	return iswprint(c);
}

int iswpunct_l(wint_t c, locale_t loc)
{
	(void)loc;
	return iswpunct(c);
}

int iswspace_l(wint_t c, locale_t loc)
{
	(void)loc;
	return iswspace(c);
}

int iswupper_l(wint_t c, locale_t loc)
{
	(void)loc;
	return iswupper(c);
}

int iswxdigit_l(wint_t c, locale_t loc)
{
	(void)loc;
	return iswxdigit(c);
}

wint_t towlower_l(wint_t c, locale_t loc)
{
	(void)loc;
	return towlower(c);
}

wint_t towupper_l(wint_t c, locale_t loc)
{
	(void)loc;
	return towupper(c);
}

wctype_t wctype_l(const char *name, locale_t loc)
{
	(void)loc;
	return wctype(name);
}

int iswctype_l(wint_t c, wctype_t type, locale_t loc)
{
	(void)loc;
	return iswctype(c, type);
}

wctrans_t wctrans_l(const char *name, locale_t loc)
{
	(void)loc;
	return wctrans(name);
}

wint_t towctrans_l(wint_t c, wctrans_t t, locale_t loc)
{
	(void)loc;
	return towctrans(c, t);
}

int strcoll_l(const char *a, const char *b, locale_t loc)
{
	(void)loc;
	return strcoll(a, b);
}

size_t strxfrm_l(char *restrict dst, const char *restrict src, size_t n,
    locale_t loc)
{
	(void)loc;
	return strxfrm(dst, src, n);
}

char *strerror_l(int err, locale_t loc)
{
	(void)loc;
	return strerror(err);
}

int wcscoll_l(const wchar_t *a, const wchar_t *b, locale_t loc)
{
	(void)loc;
	return wcscoll(a, b);
}

size_t wcsxfrm_l(wchar_t *restrict dst, const wchar_t *restrict src,
    size_t n, locale_t loc)
{
	(void)loc;
	return wcsxfrm(dst, src, n);
}

size_t strftime_l(char *restrict s, size_t max, const char *restrict fmt,
    const struct tm *restrict tm, locale_t loc)
{
	(void)loc;
	return strftime(s, max, fmt, tm);
}

float strtof_l(const char *restrict s, char **restrict end, locale_t loc)
{
	(void)loc;
	return strtof(s, end);
}

double strtod_l(const char *restrict s, char **restrict end, locale_t loc)
{
	(void)loc;
	return strtod(s, end);
}

long double strtold_l(const char *restrict s, char **restrict end,
    locale_t loc)
{
	(void)loc;
	return strtold(s, end);
}
