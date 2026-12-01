/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _TIME_H
#define _TIME_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#include <sys/types.h>
#include <abi/time.h>

#define CLOCKS_PER_SEC	1000000L

struct timespec {
	time_t	tv_sec;
	long	tv_nsec;
	long	__reserved;	/* keeps the kernel's 16-byte layout */
};

struct tm {
	int	tm_sec;
	int	tm_min;
	int	tm_hour;
	int	tm_mday;
	int	tm_mon;
	int	tm_year;
	int	tm_wday;
	int	tm_yday;
	int	tm_isdst;
};

time_t time(time_t *t);
double difftime(time_t a, time_t b);
clock_t clock(void);
int clock_gettime(clockid_t clk, struct timespec *ts);
int nanosleep(const struct timespec *req, struct timespec *rem);
#define TIMER_ABSTIME	1
int clock_nanosleep(clockid_t clk, int flags, const struct timespec *req,
    struct timespec *rem);
time_t timegm(struct tm *tm);
struct tm *gmtime(const time_t *t);
struct tm *gmtime_r(const time_t *restrict t, struct tm *restrict tm);
struct tm *localtime(const time_t *t);
struct tm *localtime_r(const time_t *restrict t, struct tm *restrict tm);
time_t mktime(struct tm *tm);
size_t strftime(char *restrict s, size_t max, const char *restrict fmt,
    const struct tm *restrict tm);
char *asctime(const struct tm *tm);
char *ctime(const time_t *t);
char *asctime_r(const struct tm *restrict tm, char *restrict buf);
char *ctime_r(const time_t *t, char *buf);
void tzset(void);

extern char *tzname[2];
extern long timezone;
extern int daylight;

#include <bits/locale_t.h>
size_t strftime_l(char *restrict s, size_t max, const char *restrict fmt,
    const struct tm *restrict tm, locale_t loc);

__END_DECLS

#endif
