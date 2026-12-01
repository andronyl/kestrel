/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * Calendar time.  The system clock runs in UTC and there is no time zone
 * database, so local time is UTC.
 */
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/times.h>
#include <time.h>
#include <unistd.h>

char *tzname[2] = { "UTC", "UTC" };
long timezone;
int daylight;

void tzset(void)
{
}

time_t time(time_t *t)
{
	struct timespec ts;
	time_t now = -1;

	if (clock_gettime(CLOCK_REALTIME, &ts) == 0)
		now = ts.tv_sec;
	if (t)
		*t = now;
	return now;
}

double difftime(time_t a, time_t b)
{
	return (double)(a - b);
}

clock_t clock(void)
{
	struct tms t;

	if (times(&t) == (clock_t)-1)
		return -1;
	return (t.tms_utime + t.tms_stime) * (CLOCKS_PER_SEC / __K_CLK_TCK);
}

unsigned sleep(unsigned seconds)
{
	struct timespec req = { .tv_sec = seconds }, rem;

	if (nanosleep(&req, &rem) < 0)
		return rem.tv_sec + (rem.tv_nsec > 0);
	return 0;
}

int usleep(useconds_t usec)
{
	struct timespec req = {
		.tv_sec = usec / 1000000,
		.tv_nsec = (usec % 1000000) * 1000,
	};

	return nanosleep(&req, NULL);
}

/* Days since the epoch <-> civil date (H. Hinnant's algorithms). */
static long long days_from_civil(long long y, unsigned m, unsigned d)
{
	y -= m <= 2;
	long long era = (y >= 0 ? y : y - 399) / 400;
	unsigned yoe = (unsigned)(y - era * 400);
	unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
	unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
	return era * 146097 + (long long)doe - 719468;
}

struct tm *gmtime_r(const time_t *restrict t, struct tm *restrict tm)
{
	long long days = *t / 86400;
	long long secs = *t % 86400;

	if (secs < 0) {
		secs += 86400;
		days--;
	}
	tm->tm_hour = secs / 3600;
	tm->tm_min = (secs % 3600) / 60;
	tm->tm_sec = secs % 60;
	tm->tm_wday = (int)(((days % 7) + 11) % 7);	/* 1970-01-01: Thu */

	long long z = days + 719468;
	long long era = (z >= 0 ? z : z - 146096) / 146097;
	unsigned doe = (unsigned)(z - era * 146097);
	unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
	long long y = (long long)yoe + era * 400;
	unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
	unsigned mp = (5 * doy + 2) / 153;
	unsigned d = doy - (153 * mp + 2) / 5 + 1;
	unsigned m = mp < 10 ? mp + 3 : mp - 9;
	y += m <= 2;

	tm->tm_year = (int)(y - 1900);
	tm->tm_mon = m - 1;
	tm->tm_mday = d;
	tm->tm_yday = (int)(days - days_from_civil(y, 1, 1));
	tm->tm_isdst = 0;
	return tm;
}

struct tm *gmtime(const time_t *t)
{
	static struct tm tm;

	return gmtime_r(t, &tm);
}

struct tm *localtime_r(const time_t *restrict t, struct tm *restrict tm)
{
	return gmtime_r(t, tm);
}

struct tm *localtime(const time_t *t)
{
	return gmtime(t);
}

time_t mktime(struct tm *tm)
{
	/* Normalise month into range, carrying into the year. */
	long long year = (long long)tm->tm_year + 1900 + tm->tm_mon / 12;
	int mon = tm->tm_mon % 12;

	if (mon < 0) {
		mon += 12;
		year--;
	}
	long long days = days_from_civil(year, mon + 1, 1) + tm->tm_mday - 1;
	time_t t = days * 86400 + (long long)tm->tm_hour * 3600 +
	    (long long)tm->tm_min * 60 + tm->tm_sec;
	gmtime_r(&t, tm);
	return t;
}

/* Kestrel keeps UTC as local time, so this is mktime(). */
time_t timegm(struct tm *tm)
{
	return mktime(tm);
}

static const char *const wday_name[] = {
	"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday",
	"Saturday",
};

static const char *const mon_name[] = {
	"January", "February", "March", "April", "May", "June", "July",
	"August", "September", "October", "November", "December",
};

size_t strftime(char *restrict s, size_t max, const char *restrict fmt,
    const struct tm *restrict tm)
{
	size_t n = 0;
	char tmp[64];

	for (; *fmt; fmt++) {
		const char *add = tmp;
		if (*fmt != '%') {
			tmp[0] = *fmt;
			tmp[1] = '\0';
		} else {
			fmt++;
			if (*fmt == 'E' || *fmt == 'O')
				fmt++;
			switch (*fmt) {
			case 'a':
				snprintf(tmp, sizeof(tmp), "%.3s",
				    wday_name[tm->tm_wday % 7]);
				break;
			case 'A':
				add = wday_name[tm->tm_wday % 7];
				break;
			case 'b':
			case 'h':
				snprintf(tmp, sizeof(tmp), "%.3s",
				    mon_name[tm->tm_mon % 12]);
				break;
			case 'B':
				add = mon_name[tm->tm_mon % 12];
				break;
			case 'c':
				strftime(tmp, sizeof(tmp), "%a %b %e %H:%M:%S %Y",
				    tm);
				break;
			case 'C':
				snprintf(tmp, sizeof(tmp), "%02d",
				    (tm->tm_year + 1900) / 100);
				break;
			case 'd':
				snprintf(tmp, sizeof(tmp), "%02d", tm->tm_mday);
				break;
			case 'D':
				strftime(tmp, sizeof(tmp), "%m/%d/%y", tm);
				break;
			case 'e':
				snprintf(tmp, sizeof(tmp), "%2d", tm->tm_mday);
				break;
			case 'F':
				strftime(tmp, sizeof(tmp), "%Y-%m-%d", tm);
				break;
			case 'H':
				snprintf(tmp, sizeof(tmp), "%02d", tm->tm_hour);
				break;
			case 'I':
				snprintf(tmp, sizeof(tmp), "%02d",
				    tm->tm_hour % 12 ? tm->tm_hour % 12 : 12);
				break;
			case 'j':
				snprintf(tmp, sizeof(tmp), "%03d",
				    tm->tm_yday + 1);
				break;
			case 'm':
				snprintf(tmp, sizeof(tmp), "%02d", tm->tm_mon + 1);
				break;
			case 'M':
				snprintf(tmp, sizeof(tmp), "%02d", tm->tm_min);
				break;
			case 'n':
				add = "\n";
				break;
			case 'p':
				add = tm->tm_hour < 12 ? "AM" : "PM";
				break;
			case 'r':
				strftime(tmp, sizeof(tmp), "%I:%M:%S %p", tm);
				break;
			case 'R':
				strftime(tmp, sizeof(tmp), "%H:%M", tm);
				break;
			case 's': {
				struct tm copy = *tm;
				snprintf(tmp, sizeof(tmp), "%lld",
				    (long long)mktime(&copy));
				break;
			}
			case 'S':
				snprintf(tmp, sizeof(tmp), "%02d", tm->tm_sec);
				break;
			case 't':
				add = "\t";
				break;
			case 'T':
				strftime(tmp, sizeof(tmp), "%H:%M:%S", tm);
				break;
			case 'u':
				snprintf(tmp, sizeof(tmp), "%d",
				    tm->tm_wday ? tm->tm_wday : 7);
				break;
			case 'w':
				snprintf(tmp, sizeof(tmp), "%d", tm->tm_wday);
				break;
			case 'x':
				strftime(tmp, sizeof(tmp), "%m/%d/%y", tm);
				break;
			case 'X':
				strftime(tmp, sizeof(tmp), "%H:%M:%S", tm);
				break;
			case 'y':
				snprintf(tmp, sizeof(tmp), "%02d",
				    (tm->tm_year + 1900) % 100);
				break;
			case 'Y':
				snprintf(tmp, sizeof(tmp), "%d",
				    tm->tm_year + 1900);
				break;
			case 'z':
				add = "+0000";
				break;
			case 'Z':
				add = "UTC";
				break;
			case '%':
				add = "%";
				break;
			default:
				tmp[0] = '%';
				tmp[1] = *fmt;
				tmp[2] = '\0';
				if (!*fmt)
					fmt--;
				break;
			}
		}
		size_t len = strlen(add);
		if (n + len >= max)
			return 0;
		memcpy(s + n, add, len);
		n += len;
	}
	if (n >= max)
		return 0;
	s[n] = '\0';
	return n;
}

char *asctime(const struct tm *tm)
{
	static char buf[32];

	strftime(buf, sizeof(buf), "%a %b %e %H:%M:%S %Y\n", tm);
	return buf;
}

char *ctime(const time_t *t)
{
	return asctime(localtime(t));
}

char *asctime_r(const struct tm *restrict tm, char *restrict buf)
{
	/* POSIX gives the buffer as at least 26 bytes. */
	return strftime(buf, 26, "%a %b %e %H:%M:%S %Y\n", tm) ? buf : NULL;
}

char *ctime_r(const time_t *t, char *buf)
{
	struct tm tm;

	return localtime_r(t, &tm) ? asctime_r(&tm, buf) : NULL;
}
