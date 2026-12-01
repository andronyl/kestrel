/* SPDX-License-Identifier: BSD-2-Clause */
/* BSD error reporting: "progname: message[: strerror(errno)]". */
#ifndef _ERR_H
#define _ERR_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#include <stdarg.h>

extern const char *__progname;

_Noreturn void err(int status, const char *fmt, ...)
    __attribute__((format(printf, 2, 3)));
_Noreturn void errx(int status, const char *fmt, ...)
    __attribute__((format(printf, 2, 3)));
void warn(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void warnx(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void vwarn(const char *fmt, va_list ap);
void vwarnx(const char *fmt, va_list ap);

__END_DECLS

#endif
