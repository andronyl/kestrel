/* SPDX-License-Identifier: BSD-2-Clause */
#include <kernel.h>
#include <tty.h>
#include <x86.h>

/*
 * A small vsnprintf supporting the conversions the kernel actually uses:
 * %d %i %u %x %X %o %p %s %c %%, with flags '-' and '0', a field width,
 * a precision for strings, and the 'l' and 'll' length modifiers.
 */

struct outbuf {
	char *buf;
	size_t size;
	size_t len;
};

static void out(struct outbuf *o, char c)
{
	if (o->len + 1 < o->size)
		o->buf[o->len] = c;
	o->len++;
}

static void out_number(struct outbuf *o, uint64_t v, unsigned base,
    bool upper, bool neg, int width, bool zero, bool left)
{
	const char *digits = upper ? "0123456789ABCDEF" : "0123456789abcdef";
	char tmp[24];
	int n = 0;

	do {
		tmp[n++] = digits[v % base];
		v /= base;
	} while (v);

	int len = n + neg;
	if (neg && zero)
		out(o, '-');
	if (!left)
		for (; width > len; width--)
			out(o, zero ? '0' : ' ');
	if (neg && !zero)
		out(o, '-');
	while (n)
		out(o, tmp[--n]);
	for (; width > len; width--)
		out(o, ' ');
}

int vsnprintf(char *buf, size_t size, const char *fmt, va_list ap)
{
	struct outbuf o = { buf, size, 0 };

	for (; *fmt; fmt++) {
		if (*fmt != '%') {
			out(&o, *fmt);
			continue;
		}

		bool left = false, zero = false;
		int width = 0, prec = -1, lng = 0;

		for (;; fmt++) {
			if (fmt[1] == '-')
				left = true;
			else if (fmt[1] == '0')
				zero = true;
			else
				break;
		}
		fmt++;
		if (*fmt == '*') {
			width = va_arg(ap, int);
			fmt++;
		}
		while (*fmt >= '0' && *fmt <= '9')
			width = width * 10 + (*fmt++ - '0');
		if (*fmt == '.') {
			prec = 0;
			fmt++;
			if (*fmt == '*') {
				prec = va_arg(ap, int);
				fmt++;
			}
			while (*fmt >= '0' && *fmt <= '9')
				prec = prec * 10 + (*fmt++ - '0');
		}
		while (*fmt == 'l') {
			lng++;
			fmt++;
		}
		if (*fmt == 'z')
			fmt++;
		if (left)
			zero = false;

		switch (*fmt) {
		case 'd':
		case 'i': {
			int64_t v = lng >= 2 ? va_arg(ap, int64_t) :
			    lng ? va_arg(ap, long) : va_arg(ap, int);
			bool neg = v < 0;
			out_number(&o, neg ? -(uint64_t)v : (uint64_t)v, 10,
			    false, neg, width, zero, left);
			break;
		}
		case 'u':
		case 'x':
		case 'X':
		case 'o': {
			uint64_t v = lng >= 2 ? va_arg(ap, uint64_t) :
			    lng ? va_arg(ap, unsigned long) :
			    va_arg(ap, unsigned int);
			unsigned base = *fmt == 'u' ? 10 : *fmt == 'o' ? 8 : 16;
			out_number(&o, v, base, *fmt == 'X', false, width,
			    zero, left);
			break;
		}
		case 'p':
			out(&o, '0');
			out(&o, 'x');
			out_number(&o, (uintptr_t)va_arg(ap, void *), 16, false,
			    false, 8, true, false);
			break;
		case 'c':
			out(&o, (char)va_arg(ap, int));
			break;
		case 's': {
			const char *s = va_arg(ap, const char *);
			if (!s)
				s = "(null)";
			int len = prec >= 0 ? (int)strnlen(s, prec) :
			    (int)strlen(s);
			if (!left)
				for (; width > len; width--)
					out(&o, ' ');
			for (int i = 0; i < len; i++)
				out(&o, s[i]);
			for (; width > len; width--)
				out(&o, ' ');
			break;
		}
		case '%':
			out(&o, '%');
			break;
		case '\0':
			fmt--;
			break;
		default:
			out(&o, '%');
			out(&o, *fmt);
			break;
		}
	}

	if (size)
		buf[o.len < size ? o.len : size - 1] = '\0';
	return (int)o.len;
}

int snprintf(char *buf, size_t size, const char *fmt, ...)
{
	va_list ap;
	int n;

	va_start(ap, fmt);
	n = vsnprintf(buf, size, fmt, ap);
	va_end(ap);
	return n;
}

void vprintk(const char *fmt, va_list ap)
{
	char buf[512];
	int n = vsnprintf(buf, sizeof(buf), fmt, ap);

	if (n >= (int)sizeof(buf))
		n = sizeof(buf) - 1;
	console_write_raw(buf, n);
}

void printk(const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	vprintk(fmt, ap);
	va_end(ap);
}

void panic(const char *fmt, ...)
{
	va_list ap;

	cli();
	printk("\nkernel panic: ");
	va_start(ap, fmt);
	vprintk(fmt, ap);
	va_end(ap);
	printk("\n");
	for (;;)
		hlt();
}
