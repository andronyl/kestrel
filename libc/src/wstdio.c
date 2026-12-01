/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * Wide-character stream I/O.  Streams hold bytes; wide characters are
 * read and written in UTF-8, the encoding of every Kestrel locale.
 * Streams have no orientation: fwide reports what was asked of it, and
 * byte and wide functions may be mixed.
 */
#include <errno.h>
#include <stdio.h>
#include <wchar.h>

wint_t fgetwc(FILE *f)
{
	mbstate_t st = { 0 };
	wint_t ret = WEOF;
	char b;
	wchar_t wc;
	int c;

	flockfile(f);
	while ((c = getc_unlocked(f)) != EOF) {
		b = (char)c;
		size_t r = mbrtowc(&wc, &b, 1, &st);
		if (r == (size_t)-2)
			continue;		/* more bytes to come */
		if (r != (size_t)-1)		/* else EILSEQ */
			ret = wc;
		break;
	}
	funlockfile(f);
	return ret;
}

wint_t getwc(FILE *f)
{
	return fgetwc(f);
}

wint_t getwchar(void)
{
	return fgetwc(stdin);
}

/* Push back the character's bytes, last first, so they read in order. */
wint_t ungetwc(wint_t wc, FILE *f)
{
	char buf[4];
	size_t n;

	if (wc == WEOF || (n = wcrtomb(buf, wc, NULL)) == (size_t)-1)
		return WEOF;
	flockfile(f);
	while (n > 0)
		if (ungetc((unsigned char)buf[--n], f) == EOF) {
			wc = WEOF;
			break;
		}
	funlockfile(f);
	return wc;
}

wint_t fputwc(wchar_t wc, FILE *f)
{
	char buf[4];
	size_t n = wcrtomb(buf, wc, NULL);

	if (n == (size_t)-1)
		return WEOF;
	return fwrite(buf, 1, n, f) == n ? (wint_t)wc : WEOF;
}

wint_t putwc(wchar_t wc, FILE *f)
{
	return fputwc(wc, f);
}

wint_t putwchar(wchar_t wc)
{
	return fputwc(wc, stdout);
}

wchar_t *fgetws(wchar_t *restrict s, int n, FILE *restrict f)
{
	int i = 0;
	wint_t c;

	if (n <= 0)
		return NULL;
	while (i < n - 1) {
		if ((c = fgetwc(f)) == WEOF) {
			if (i == 0 || ferror(f))
				return NULL;
			break;
		}
		s[i++] = c;
		if (c == L'\n')
			break;
	}
	s[i] = 0;
	return s;
}

int fputws(const wchar_t *restrict s, FILE *restrict f)
{
	for (; *s; s++)
		if (fputwc(*s, f) == WEOF)
			return -1;
	return 0;
}

int fwide(FILE *f, int mode)
{
	(void)f;
	return mode;
}
