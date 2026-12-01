/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * Multibyte and wide-character conversion, and wide strings.
 *
 * In a UTF-8 locale a multibyte character is 1-4 bytes of strict UTF-8:
 * overlong forms, UTF-16 surrogates and values above U+10FFFF are
 * rejected with EILSEQ.  In the C locale every byte is one character
 * with the same value.
 */
#include <errno.h>
#include <limits.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

extern bool __ctype_utf8;

size_t __mb_cur_max(void)
{
	return __ctype_utf8 ? 4 : 1;
}

/* Lower bound for each sequence length, to reject overlong forms. */
static const unsigned min_value[5] = { 0, 0, 0x80, 0x800, 0x10000 };

size_t mbrtowc(wchar_t *restrict pwc, const char *restrict s, size_t n,
    mbstate_t *restrict ps)
{
	static mbstate_t internal;
	const unsigned char *p = (const unsigned char *)s;

	if (!ps)
		ps = &internal;
	if (!s) {
		/* Equivalent to mbrtowc(NULL, "", 1, ps): reset. */
		if (ps->__state) {
			ps->__state = 0;
			errno = EILSEQ;
			return (size_t)-1;
		}
		return 0;
	}
	if (n == 0)
		return (size_t)-2;

	if (!__ctype_utf8) {
		if (pwc)
			*pwc = *p;
		return *p ? 1 : 0;
	}

	/* __state: remaining bytes in bits 24-26, length in 28-30, value. */
	unsigned need = ps->__state >> 24 & 7;
	unsigned total = ps->__state >> 28 & 7;
	unsigned value = ps->__state & 0xffffff;
	size_t used = 0;

	if (!need) {
		unsigned c = p[used++];
		if (c < 0x80) {
			if (pwc)
				*pwc = c;
			return c ? 1 : 0;
		}
		if (c >= 0xc2 && c <= 0xdf) {
			need = 1;
			value = c & 0x1f;
		} else if (c >= 0xe0 && c <= 0xef) {
			need = 2;
			value = c & 0x0f;
		} else if (c >= 0xf0 && c <= 0xf4) {
			need = 3;
			value = c & 0x07;
		} else {
			errno = EILSEQ;
			return (size_t)-1;
		}
		total = need + 1;
	}
	for (; need && used < n; need--) {
		unsigned c = p[used++];
		if ((c & 0xc0) != 0x80) {
			ps->__state = 0;
			errno = EILSEQ;
			return (size_t)-1;
		}
		value = value << 6 | (c & 0x3f);
	}
	if (need) {
		ps->__state = total << 28 | need << 24 | value;
		return (size_t)-2;
	}
	ps->__state = 0;
	if (value < min_value[total] || value > 0x10ffff ||
	    (value >= 0xd800 && value <= 0xdfff)) {
		errno = EILSEQ;
		return (size_t)-1;
	}
	if (pwc)
		*pwc = value;
	return value ? used : 0;
}

size_t wcrtomb(char *restrict s, wchar_t wc, mbstate_t *restrict ps)
{
	unsigned char *p = (unsigned char *)s;
	unsigned c = wc;
	(void)ps;

	if (!s)
		return 1;
	if (!__ctype_utf8) {
		if (c > 0xff) {
			errno = EILSEQ;
			return (size_t)-1;
		}
		*p = c;
		return 1;
	}
	if (c < 0x80) {
		p[0] = c;
		return 1;
	}
	if (c < 0x800) {
		p[0] = 0xc0 | c >> 6;
		p[1] = 0x80 | (c & 0x3f);
		return 2;
	}
	if (c >= 0xd800 && c <= 0xdfff) {
		errno = EILSEQ;
		return (size_t)-1;
	}
	if (c < 0x10000) {
		p[0] = 0xe0 | c >> 12;
		p[1] = 0x80 | (c >> 6 & 0x3f);
		p[2] = 0x80 | (c & 0x3f);
		return 3;
	}
	if (c <= 0x10ffff) {
		p[0] = 0xf0 | c >> 18;
		p[1] = 0x80 | (c >> 12 & 0x3f);
		p[2] = 0x80 | (c >> 6 & 0x3f);
		p[3] = 0x80 | (c & 0x3f);
		return 4;
	}
	errno = EILSEQ;
	return (size_t)-1;
}

int mbsinit(const mbstate_t *ps)
{
	return !ps || !ps->__state;
}

size_t mbrlen(const char *restrict s, size_t n, mbstate_t *restrict ps)
{
	static mbstate_t internal;

	return mbrtowc(NULL, s, n, ps ? ps : &internal);
}

wint_t btowc(int c)
{
	if (c < 0 || c > 0xff)
		return WEOF;
	if (__ctype_utf8 && c >= 0x80)
		return WEOF;
	return c;
}

int wctob(wint_t c)
{
	if (c < 0 || c > (__ctype_utf8 ? 0x7f : 0xff))
		return -1;
	return c;
}

int mblen(const char *s, size_t n)
{
	static mbstate_t state;
	size_t r;

	if (!s) {
		state.__state = 0;
		return 0;	/* UTF-8 has no shift states */
	}
	r = mbrtowc(NULL, s, n, &state);
	if (r == (size_t)-2) {
		state.__state = 0;
		errno = EILSEQ;
		return -1;
	}
	return (int)r;
}

int mbtowc(wchar_t *restrict pwc, const char *restrict s, size_t n)
{
	mbstate_t st = { 0 };
	size_t r;

	if (!s)
		return 0;
	r = mbrtowc(pwc, s, n, &st);
	if (r == (size_t)-2) {
		errno = EILSEQ;
		return -1;
	}
	return (int)r;
}

int wctomb(char *s, wchar_t wc)
{
	if (!s)
		return 0;
	return (int)wcrtomb(s, wc, NULL);
}

/*
 * Convert at most nms bytes of *src.  A character cut off by that limit
 * is left in *ps, to be finished by the next call.
 */
size_t mbsnrtowcs(wchar_t *restrict dst, const char **restrict src,
    size_t nms, size_t len, mbstate_t *restrict ps)
{
	static mbstate_t internal;
	const char *s = *src;
	size_t n = 0;

	if (!ps)
		ps = &internal;
	while (!dst || n < len) {
		wchar_t wc;
		size_t r = mbrtowc(&wc, s, nms < 4 ? nms : 4, ps);
		if (r == (size_t)-1)
			return r;
		if (r == (size_t)-2) {		/* the limit split a character */
			s += nms;
			break;
		}
		if (r == 0) {
			if (dst) {
				dst[n] = 0;
				*src = NULL;
			}
			return n;
		}
		if (dst)
			dst[n] = wc;
		s += r;
		nms -= r;
		n++;
	}
	if (dst)
		*src = s;
	return n;
}

size_t mbsrtowcs(wchar_t *restrict dst, const char **restrict src,
    size_t len, mbstate_t *restrict ps)
{
	return mbsnrtowcs(dst, src, (size_t)-1, len, ps);
}

/* Convert at most nwc wide characters of *src. */
size_t wcsnrtombs(char *restrict dst, const wchar_t **restrict src,
    size_t nwc, size_t len, mbstate_t *restrict ps)
{
	const wchar_t *w = *src;
	char buf[4];
	size_t n = 0;

	for (; nwc > 0; w++, nwc--) {
		size_t r = wcrtomb(buf, *w, ps);
		if (r == (size_t)-1)
			return r;
		if (dst && n + r > len)
			break;
		if (dst)
			memcpy(dst + n, buf, r);
		if (!*w) {
			if (dst)
				*src = NULL;
			return n;
		}
		n += r;
	}
	if (dst)
		*src = w;
	return n;
}

size_t wcsrtombs(char *restrict dst, const wchar_t **restrict src,
    size_t len, mbstate_t *restrict ps)
{
	return wcsnrtombs(dst, src, (size_t)-1, len, ps);
}

size_t mbstowcs(wchar_t *restrict dst, const char *restrict src, size_t n)
{
	mbstate_t st = { 0 };
	const char *s = src;

	return mbsrtowcs(dst, &s, n, &st);
}

size_t wcstombs(char *restrict dst, const wchar_t *restrict src, size_t n)
{
	mbstate_t st = { 0 };
	const wchar_t *s = src;

	return wcsrtombs(dst, &s, n, &st);
}

/* --------------------------------------------------------- wide strings */

size_t wcslen(const wchar_t *s)
{
	size_t n = 0;

	while (s[n])
		n++;
	return n;
}

wchar_t *wcscpy(wchar_t *restrict d, const wchar_t *restrict s)
{
	wchar_t *r = d;

	while ((*d++ = *s++))
		;
	return r;
}

wchar_t *wcsncpy(wchar_t *restrict d, const wchar_t *restrict s, size_t n)
{
	size_t i = 0;

	for (; i < n && s[i]; i++)
		d[i] = s[i];
	for (; i < n; i++)
		d[i] = 0;
	return d;
}

wchar_t *wcscat(wchar_t *restrict d, const wchar_t *restrict s)
{
	wcscpy(d + wcslen(d), s);
	return d;
}

int wcscmp(const wchar_t *a, const wchar_t *b)
{
	while (*a && *a == *b)
		a++, b++;
	return *a < *b ? -1 : *a > *b;
}

int wcsncmp(const wchar_t *a, const wchar_t *b, size_t n)
{
	for (; n; n--, a++, b++) {
		if (*a != *b)
			return *a < *b ? -1 : 1;
		if (!*a)
			break;
	}
	return 0;
}

int wcscoll(const wchar_t *a, const wchar_t *b)
{
	return wcscmp(a, b);
}

wchar_t *wcschr(const wchar_t *s, wchar_t c)
{
	for (;; s++) {
		if (*s == c)
			return (wchar_t *)s;
		if (!*s)
			return NULL;
	}
}

wchar_t *wcsrchr(const wchar_t *s, wchar_t c)
{
	const wchar_t *last = NULL;

	for (;; s++) {
		if (*s == c)
			last = s;
		if (!*s)
			return (wchar_t *)last;
	}
}

wchar_t *wcsstr(const wchar_t *h, const wchar_t *n)
{
	size_t len = wcslen(n);

	if (!len)
		return (wchar_t *)h;
	for (; *h; h++)
		if (wcsncmp(h, n, len) == 0)
			return (wchar_t *)h;
	return NULL;
}

size_t wcsspn(const wchar_t *s, const wchar_t *accept)
{
	size_t n = 0;

	while (s[n] && wcschr(accept, s[n]))
		n++;
	return n;
}

size_t wcscspn(const wchar_t *s, const wchar_t *reject)
{
	size_t n = 0;

	while (s[n] && !wcschr(reject, s[n]))
		n++;
	return n;
}

wchar_t *wcsdup(const wchar_t *s)
{
	size_t n = (wcslen(s) + 1) * sizeof(wchar_t);
	wchar_t *d = malloc(n);

	return d ? memcpy(d, s, n) : NULL;
}

wchar_t *wmemcpy(wchar_t *restrict d, const wchar_t *restrict s, size_t n)
{
	return memcpy(d, s, n * sizeof(wchar_t));
}

wchar_t *wmemmove(wchar_t *d, const wchar_t *s, size_t n)
{
	return memmove(d, s, n * sizeof(wchar_t));
}

wchar_t *wmemset(wchar_t *d, wchar_t c, size_t n)
{
	for (size_t i = 0; i < n; i++)
		d[i] = c;
	return d;
}

int wmemcmp(const wchar_t *a, const wchar_t *b, size_t n)
{
	for (size_t i = 0; i < n; i++)
		if (a[i] != b[i])
			return a[i] < b[i] ? -1 : 1;
	return 0;
}

wchar_t *wmemchr(const wchar_t *s, wchar_t c, size_t n)
{
	for (size_t i = 0; i < n; i++)
		if (s[i] == c)
			return (wchar_t *)&s[i];
	return NULL;
}

/* Convert to a narrow string and let strtol() do the work. */
static char *narrow(const wchar_t *s, size_t *consumed)
{
	size_t n = 0;

	while (s[n] && s[n] < 0x80)
		n++;
	char *b = malloc(n + 1);
	if (!b)
		return NULL;
	for (size_t i = 0; i < n; i++)
		b[i] = (char)s[i];
	b[n] = '\0';
	*consumed = n;
	return b;
}

/*
 * The wcsto* functions: each converts the narrow copy with its strto*
 * counterpart, then maps the end pointer back.
 */
#define WCSTO(name, type, call)						\
type name(const wchar_t *restrict s, wchar_t **restrict end WCSTO_ARGS) \
{									\
	size_t n;							\
	char *b = narrow(s, &n), *e;					\
	type v;								\
									\
	if (!b) {							\
		if (end)						\
			*end = (wchar_t *)s;				\
		return 0;						\
	}								\
	v = call;							\
	if (end)							\
		*end = (wchar_t *)s + (e - b);				\
	free(b);							\
	return v;							\
}

#define WCSTO_ARGS , int base
WCSTO(wcstol, long, strtol(b, &e, base))
WCSTO(wcstoul, unsigned long, strtoul(b, &e, base))
WCSTO(wcstoll, long long, strtoll(b, &e, base))
WCSTO(wcstoull, unsigned long long, strtoull(b, &e, base))
#undef WCSTO_ARGS
#define WCSTO_ARGS
WCSTO(wcstod, double, strtod(b, &e))
WCSTO(wcstof, float, strtof(b, &e))
WCSTO(wcstold, long double, strtold(b, &e))
#undef WCSTO_ARGS

wchar_t *wcspbrk(const wchar_t *s, const wchar_t *accept)
{
	s += wcscspn(s, accept);
	return *s ? (wchar_t *)s : NULL;
}

wchar_t *wcsncat(wchar_t *restrict d, const wchar_t *restrict s, size_t n)
{
	wchar_t *p = d + wcslen(d);

	while (n-- && *s)
		*p++ = *s++;
	*p = 0;
	return d;
}

size_t wcsnlen(const wchar_t *s, size_t max)
{
	size_t n = 0;

	while (n < max && s[n])
		n++;
	return n;
}

wchar_t *wcstok(wchar_t *restrict s, const wchar_t *restrict sep,
    wchar_t **restrict save)
{
	if (!s)
		s = *save;
	s += wcsspn(s, sep);
	if (!*s) {
		*save = s;
		return NULL;
	}
	*save = s + wcscspn(s, sep);
	if (**save)
		*(*save)++ = 0;
	return s;
}

/* Only the C locale: collation is code point order. */
size_t wcsxfrm(wchar_t *restrict d, const wchar_t *restrict s, size_t n)
{
	size_t len = wcslen(s);

	if (len < n)
		wmemcpy(d, s, len + 1);
	return len;
}

/*
 * swprintf: the format is converted to a multibyte string, formatted by
 * vsnprintf, and the result converted back.  Like the format, %s takes
 * a multibyte string and %ls a wide one.  A result that does not fit in
 * n wide characters is an error (-1), as C requires.
 */
int vswprintf(wchar_t *restrict s, size_t n, const wchar_t *restrict fmt,
    va_list ap)
{
	const wchar_t *f = fmt;
	size_t flen = wcsrtombs(NULL, &f, 0, NULL);
	char *nfmt, *out;
	int len;
	va_list aq;

	if (flen == (size_t)-1 || !(nfmt = malloc(flen + 1)))
		return -1;
	f = fmt;
	wcsrtombs(nfmt, &f, flen + 1, NULL);
	va_copy(aq, ap);
	len = vsnprintf(NULL, 0, nfmt, aq);
	va_end(aq);
	if (len < 0 || !(out = malloc(len + 1))) {
		free(nfmt);
		return -1;
	}
	vsnprintf(out, len + 1, nfmt, ap);
	free(nfmt);

	size_t wlen = mbstowcs(NULL, out, 0);
	if (wlen == (size_t)-1 || wlen >= n) {
		free(out);
		if (n)
			s[0] = 0;
		errno = EOVERFLOW;
		return -1;
	}
	mbstowcs(s, out, n);
	free(out);
	return (int)wlen;
}

int swprintf(wchar_t *restrict s, size_t n, const wchar_t *restrict fmt, ...)
{
	va_list ap;
	int r;

	va_start(ap, fmt);
	r = vswprintf(s, n, fmt, ap);
	va_end(ap);
	return r;
}
