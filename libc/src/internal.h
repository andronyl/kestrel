/* SPDX-License-Identifier: BSD-2-Clause */
/* Internal interfaces shared between libc source files. */
#ifndef _LIBC_INTERNAL_H
#define _LIBC_INTERNAL_H

#include <errno.h>
#include <stddef.h>
#include <abi/syscall.h>

static inline long __syscall0(long n)
{
	long r;
	__asm__ volatile("int $0x80" : "=a"(r) : "a"(n) : "memory");
	return r;
}

static inline long __syscall1(long n, long a)
{
	long r;
	__asm__ volatile("int $0x80" : "=a"(r) : "a"(n), "b"(a) : "memory");
	return r;
}

static inline long __syscall2(long n, long a, long b)
{
	long r;
	__asm__ volatile("int $0x80" : "=a"(r) : "a"(n), "b"(a), "c"(b)
	    : "memory");
	return r;
}

static inline long __syscall3(long n, long a, long b, long c)
{
	long r;
	__asm__ volatile("int $0x80" : "=a"(r)
	    : "a"(n), "b"(a), "c"(b), "d"(c) : "memory");
	return r;
}

static inline long __syscall4(long n, long a, long b, long c, long d)
{
	long r;
	__asm__ volatile("int $0x80" : "=a"(r)
	    : "a"(n), "b"(a), "c"(b), "d"(c), "S"(d) : "memory");
	return r;
}

static inline long __syscall5(long n, long a, long b, long c, long d, long e)
{
	long r;
	__asm__ volatile("int $0x80" : "=a"(r)
	    : "a"(n), "b"(a), "c"(b), "d"(c), "S"(d), "D"(e) : "memory");
	return r;
}

/* arch.S */
long __syscall6(long n, long a, long b, long c, long d, long e, long f);

/* Turn a raw kernel result into the POSIX "-1 and errno" convention. */
static inline long __syscall_ret(long r)
{
	if ((unsigned long)r > -4096UL) {
		errno = -r;
		return -1;
	}
	return r;
}

#define __SC0(n)		__syscall_ret(__syscall0(SYS_##n))
#define __SC1(n, a)		__syscall_ret(__syscall1(SYS_##n, (long)(a)))
#define __SC2(n, a, b)		__syscall_ret(__syscall2(SYS_##n, (long)(a), \
				    (long)(b)))
#define __SC3(n, a, b, c)	__syscall_ret(__syscall3(SYS_##n, (long)(a), \
				    (long)(b), (long)(c)))
#define __SC4(n, a, b, c, d)	__syscall_ret(__syscall4(SYS_##n, (long)(a), \
				    (long)(b), (long)(c), (long)(d)))

/* stdio.c */
void __stdio_exit(void);
void __stdio_flush_linebuf(void);

/* printf.c: the formatting engine behind every printf variant. */
struct __fmt_sink {
	void	(*put)(struct __fmt_sink *s, const char *p, size_t n);
	void	*ctx;
	size_t	count;
	int	error;
};
int __vformat(struct __fmt_sink *sink, const char *fmt, __builtin_va_list ap);

/* exit.c */
void __run_atexit(void);

/* signal.c */
void __restore_rt(void);

/* C++ static destructors (cxa_atexit.c). */
int __cxa_atexit(void (*fn)(void *), void *arg, void *dso);
void __cxa_finalize(void *dso);

/* locale.c: what nl_langinfo_l needs to know of a locale_t. */
#include <locale.h>
#include <stdbool.h>
const char *__locale_name(locale_t loc, int category);
bool __locale_utf8(locale_t loc);

#endif
