/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * The formatting engine shared by every member of the printf family.
 *
 * Supports the C99 conversions d i u o x X c s p n % f F e E g G (not
 * %a), the flags - + space # 0, field width and precision
 * (including '*'), and the length modifiers hh h l ll j z t L.
 *
 * Floating point is formatted by scaling and digit extraction in double
 * precision.  Results are correctly rounded for the precisions normally
 * used but are not guaranteed to be the shortest exact representation.
 */
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "internal.h"

#define FL_LEFT		0x01
#define FL_PLUS		0x02
#define FL_SPACE	0x04
#define FL_ALT		0x08
#define FL_ZERO		0x10

enum length { L_NONE, L_HH, L_H, L_L, L_LL, L_J, L_Z, L_T, L_BIG };

struct spec {
	int	flags;
	int	width;
	int	prec;		/* -1 if absent */
	char	conv;
};

static void emit(struct __fmt_sink *s, const char *p, size_t n)
{
	if (n) {
		s->put(s, p, n);
		s->count += n;
	}
}

static void pad(struct __fmt_sink *s, char c, int n)
{
	char buf[32];

	memset(buf, c, sizeof(buf));
	while (n > 0) {
		int k = n < (int)sizeof(buf) ? n : (int)sizeof(buf);
		emit(s, buf, k);
		n -= k;
	}
}

/*
 * Emit prefix + body padded to the field width.  'zeros' extra leading
 * zeros are inserted between prefix and body (for precision).
 */
static void field(struct __fmt_sink *s, const struct spec *sp,
    const char *prefix, const char *body, int len, int zeros)
{
	int plen = strlen(prefix);
	int total = plen + zeros + len;
	int fill = sp->width > total ? sp->width - total : 0;

	if (!(sp->flags & FL_LEFT) && !(sp->flags & FL_ZERO))
		pad(s, ' ', fill);
	emit(s, prefix, plen);
	if (!(sp->flags & FL_LEFT) && (sp->flags & FL_ZERO))
		pad(s, '0', fill);
	pad(s, '0', zeros);
	emit(s, body, len);
	if (sp->flags & FL_LEFT)
		pad(s, ' ', fill);
}

static void fmt_int(struct __fmt_sink *s, struct spec *sp, uintmax_t v,
    int neg)
{
	char buf[32];
	const char *digits = sp->conv == 'X' ? "0123456789ABCDEF" :
	    "0123456789abcdef";
	unsigned base = 10;
	char prefix[4] = "";
	int len = 0;

	if (sp->conv == 'o')
		base = 8;
	else if (sp->conv == 'x' || sp->conv == 'X' || sp->conv == 'p')
		base = 16;

	if (!(v == 0 && sp->prec == 0)) {
		uintmax_t t = v;
		do {
			buf[sizeof(buf) - ++len] = digits[t % base];
			t /= base;
		} while (t);
	}

	if (neg)
		strcpy(prefix, "-");
	else if (sp->flags & FL_PLUS)
		strcpy(prefix, "+");
	else if (sp->flags & FL_SPACE)
		strcpy(prefix, " ");
	if (sp->conv == 'p' || ((sp->flags & FL_ALT) && v &&
	    (sp->conv == 'x' || sp->conv == 'X')))
		strcpy(prefix, sp->conv == 'X' ? "0X" : "0x");

	int zeros = sp->prec > len ? sp->prec - len : 0;
	if (sp->conv == 'o' && (sp->flags & FL_ALT) && zeros == 0 &&
	    (len == 0 || buf[sizeof(buf) - len] != '0'))
		zeros = 1;
	if (sp->prec >= 0)
		sp->flags &= ~FL_ZERO;
	field(s, sp, prefix, buf + sizeof(buf) - len, len, zeros);
}

/* ------------------------------------------------------------ floating */

static int is_nan(double d) { return d != d; }
static int is_inf(double d) { return d == __builtin_inf() || d == -__builtin_inf(); }

static double pow10(int n)
{
	double r = 1, b = 10;

	for (unsigned e = n < 0 ? -n : n; e; e >>= 1, b *= b)
		if (e & 1)
			r *= b;
	return n < 0 ? 1 / r : r;
}

/*
 * Produce 'ndig' significant decimal digits of d > 0 into buf and return
 * the decimal exponent of the first digit.
 */
static int decimal_digits(double d, char *buf, int ndig)
{
	int exp = 0;

	if (d == 0) {
		memset(buf, '0', ndig);
		return 0;
	}
	/* Normalise to [1, 10). */
	while (d >= 1e16) { d /= 1e16; exp += 16; }
	while (d >= 10) { d /= 10; exp++; }
	while (d < 1e-16) { d *= 1e16; exp -= 16; }
	while (d < 1) { d *= 10; exp--; }

	/* Round at the last requested digit, then extract digits. */
	d += 5 * pow10(-ndig);
	if (d >= 10) {
		d /= 10;
		exp++;
	}
	for (int i = 0; i < ndig; i++) {
		int digit = (int)d;
		if (digit > 9)
			digit = 9;
		buf[i] = '0' + digit;
		d = (d - digit) * 10;
	}
	return exp;
}

#define FBUF	400

static void fmt_float(struct __fmt_sink *s, struct spec *sp, double d)
{
	char body[FBUF];
	char digits[40];
	char prefix[2] = "";
	int len = 0;
	int upper = sp->conv == 'F' || sp->conv == 'E' || sp->conv == 'G';
	char conv = sp->conv | 32;
	int prec = sp->prec < 0 ? 6 : sp->prec;

	if (d < 0 || (d == 0 && 1 / d < 0)) {
		prefix[0] = '-';
		d = -d;
	} else if (sp->flags & FL_PLUS) {
		prefix[0] = '+';
	} else if (sp->flags & FL_SPACE) {
		prefix[0] = ' ';
	}

	if (is_nan(d) || is_inf(d)) {
		const char *t = is_nan(d) ? (upper ? "NAN" : "nan") :
		    (upper ? "INF" : "inf");
		sp->flags &= ~FL_ZERO;
		field(s, sp, prefix, t, 3, 0);
		return;
	}
	if (prec > 300)
		prec = 300;

	int strip = 0;
	if (conv == 'g') {
		/* %g picks %e or %f based on the exponent (C11 7.21.6.1). */
		int p = prec ? prec : 1;
		int x = d == 0 ? 0 : decimal_digits(d, digits, p > 17 ? 17 : p);
		if (x < -4 || x >= p) {
			conv = 'e';
			prec = p - 1;
		} else {
			conv = 'f';
			prec = p - 1 - x;
		}
		strip = !(sp->flags & FL_ALT);
	}

	if (conv == 'e') {
		int nd = prec + 1 > 17 ? 17 : prec + 1;
		int x = decimal_digits(d, digits, nd);
		body[len++] = digits[0];
		if (prec || (sp->flags & FL_ALT))
			body[len++] = '.';
		for (int i = 1; i <= prec; i++)
			body[len++] = i < nd ? digits[i] : '0';
		if (strip) {
			while (len > 1 && body[len - 1] == '0')
				len--;
			if (body[len - 1] == '.')
				len--;
		}
		body[len++] = upper ? 'E' : 'e';
		body[len++] = x < 0 ? '-' : '+';
		if (x < 0)
			x = -x;
		if (x >= 100)
			body[len++] = '0' + x / 100;
		body[len++] = '0' + (x / 10) % 10;
		body[len++] = '0' + x % 10;
	} else {
		/* %f: digits before the point, then prec digits after. */
		int x = d == 0 ? 0 : decimal_digits(d, digits, 17);
		int intdigits = x >= 0 ? x + 1 : 1;
		int nd = intdigits + prec;
		if (x < 0)
			nd = prec + x + 1;	/* significant digits we need */
		if (nd > 17)
			nd = 17;
		if (d == 0) {
			nd = 0;		/* every position prints as '0' */
		} else if (nd > 0) {
			x = decimal_digits(d, digits, nd);
		} else {
			/* Below the last place: rounds to zero or to one unit. */
			nd = 0;
			if (d >= 0.5 * pow10(-prec)) {
				digits[0] = '1';
				nd = 1;
				x = -prec;
			}
		}
		/* Digit at decimal position p (10^p) */
		for (int p = (x > 0 ? x : 0); p >= -prec; p--) {
			int idx = x - p;
			char c = (idx >= 0 && idx < nd) ? digits[idx] : '0';
			if (len < FBUF - 2)
				body[len++] = c;
			if (p == 0 && (prec || (sp->flags & FL_ALT)))
				body[len++] = '.';
		}
		if (strip && memchr(body, '.', len)) {
			while (body[len - 1] == '0')
				len--;
			if (body[len - 1] == '.')
				len--;
		}
	}
	field(s, sp, prefix, body, len, 0);
}

/* ---------------------------------------------------------------- main */

int __vformat(struct __fmt_sink *s, const char *fmt, va_list ap)
{
	while (*fmt) {
		const char *lit = fmt;
		while (*fmt && *fmt != '%')
			fmt++;
		emit(s, lit, fmt - lit);
		if (!*fmt)
			break;
		fmt++;

		struct spec sp = { 0, 0, -1, 0 };
		for (;; fmt++) {
			if (*fmt == '-') sp.flags |= FL_LEFT;
			else if (*fmt == '+') sp.flags |= FL_PLUS;
			else if (*fmt == ' ') sp.flags |= FL_SPACE;
			else if (*fmt == '#') sp.flags |= FL_ALT;
			else if (*fmt == '0') sp.flags |= FL_ZERO;
			else break;
		}
		if (*fmt == '*') {
			sp.width = va_arg(ap, int);
			if (sp.width < 0) {
				sp.flags |= FL_LEFT;
				sp.width = -sp.width;
			}
			fmt++;
		} else {
			while (*fmt >= '0' && *fmt <= '9')
				sp.width = sp.width * 10 + (*fmt++ - '0');
		}
		if (*fmt == '.') {
			fmt++;
			sp.prec = 0;
			if (*fmt == '*') {
				sp.prec = va_arg(ap, int);
				if (sp.prec < 0)
					sp.prec = -1;
				fmt++;
			} else {
				while (*fmt >= '0' && *fmt <= '9')
					sp.prec = sp.prec * 10 + (*fmt++ - '0');
			}
		}

		enum length len = L_NONE;
		switch (*fmt) {
		case 'h':
			len = fmt[1] == 'h' ? (fmt++, L_HH) : L_H;
			fmt++;
			break;
		case 'l':
			len = fmt[1] == 'l' ? (fmt++, L_LL) : L_L;
			fmt++;
			break;
		case 'j': len = L_J; fmt++; break;
		case 'z': len = L_Z; fmt++; break;
		case 't': len = L_T; fmt++; break;
		case 'L': len = L_BIG; fmt++; break;
		}

		sp.conv = *fmt;
		if (sp.flags & FL_LEFT)
			sp.flags &= ~FL_ZERO;
		if (sp.flags & FL_PLUS)
			sp.flags &= ~FL_SPACE;

		switch (*fmt) {
		case 'd':
		case 'i': {
			intmax_t v;
			switch (len) {
			case L_HH: v = (signed char)va_arg(ap, int); break;
			case L_H:  v = (short)va_arg(ap, int); break;
			case L_L:  v = va_arg(ap, long); break;
			case L_LL: v = va_arg(ap, long long); break;
			case L_J:  v = va_arg(ap, intmax_t); break;
			case L_Z:  v = va_arg(ap, long); break;
			case L_T:  v = va_arg(ap, ptrdiff_t); break;
			default:   v = va_arg(ap, int); break;
			}
			fmt_int(s, &sp, v < 0 ? -(uintmax_t)v : (uintmax_t)v,
			    v < 0);
			break;
		}
		case 'u':
		case 'o':
		case 'x':
		case 'X': {
			uintmax_t v;
			switch (len) {
			case L_HH: v = (unsigned char)va_arg(ap, unsigned); break;
			case L_H:  v = (unsigned short)va_arg(ap, unsigned); break;
			case L_L:  v = va_arg(ap, unsigned long); break;
			case L_LL: v = va_arg(ap, unsigned long long); break;
			case L_J:  v = va_arg(ap, uintmax_t); break;
			case L_Z:  v = va_arg(ap, size_t); break;
			case L_T:  v = va_arg(ap, ptrdiff_t); break;
			default:   v = va_arg(ap, unsigned); break;
			}
			sp.flags &= ~(FL_PLUS | FL_SPACE);
			fmt_int(s, &sp, v, 0);
			break;
		}
		case 'p':
			sp.flags &= ~(FL_PLUS | FL_SPACE);
			fmt_int(s, &sp, (uintptr_t)va_arg(ap, void *), 0);
			break;
		case 'c': {
			char c = (char)va_arg(ap, int);
			sp.flags &= ~FL_ZERO;
			field(s, &sp, "", &c, 1, 0);
			break;
		}
		case 's': {
			const char *str = va_arg(ap, const char *);
			if (!str)
				str = "(null)";
			int n = sp.prec >= 0 ? (int)strnlen(str, sp.prec) :
			    (int)strlen(str);
			sp.flags &= ~FL_ZERO;
			field(s, &sp, "", str, n, 0);
			break;
		}
		case 'f':
		case 'F':
		case 'e':
		case 'E':
		case 'g':
		case 'G': {
			double d = len == L_BIG ? (double)va_arg(ap, long double) :
			    va_arg(ap, double);
			fmt_float(s, &sp, d);
			break;
		}
		case 'n': {
			void *p = va_arg(ap, void *);
			switch (len) {
			case L_HH: *(signed char *)p = s->count; break;
			case L_H:  *(short *)p = s->count; break;
			case L_LL: *(long long *)p = s->count; break;
			default:   *(int *)p = s->count; break;
			}
			break;
		}
		case '%':
			emit(s, "%", 1);
			break;
		case '\0':
			return s->count;
		default:
			/* Unknown conversion: print it literally. */
			emit(s, fmt - 1, 2);
			break;
		}
		fmt++;
	}
	return s->count;
}
