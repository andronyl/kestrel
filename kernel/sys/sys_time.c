/* SPDX-License-Identifier: BSD-2-Clause */
#include <proc.h>
#include <sys.h>
#include <x86.h>

#define CMOS_INDEX	0x70
#define CMOS_DATA	0x71
#define NSEC_PER_SEC	1000000000
#define NSEC_PER_TICK	(NSEC_PER_SEC / HZ)

static time_t boot_epoch;

static uint8_t cmos_read(uint8_t reg)
{
	outb(CMOS_INDEX, reg);
	return inb(CMOS_DATA);
}

static unsigned bcd(uint8_t v)
{
	return (v & 0x0f) + (v >> 4) * 10;
}

/* Days since 1970-01-01 of a proleptic Gregorian date (H. Hinnant). */
static int64_t days_from_civil(int y, unsigned m, unsigned d)
{
	y -= m <= 2;
	int era = (y >= 0 ? y : y - 399) / 400;
	unsigned yoe = (unsigned)(y - era * 400);
	unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
	unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
	return (int64_t)era * 146097 + (int64_t)doe - 719468;
}

/* Read the battery-backed clock, which keeps UTC on this platform. */
void rtc_init(void)
{
	uint8_t sec, min, hour, day, mon, year, regb;

	while (cmos_read(0x0a) & 0x80)
		;	/* update in progress */
	sec = cmos_read(0x00);
	min = cmos_read(0x02);
	hour = cmos_read(0x04);
	day = cmos_read(0x07);
	mon = cmos_read(0x08);
	year = cmos_read(0x09);
	regb = cmos_read(0x0b);

	bool pm = hour & 0x80;
	hour &= 0x7f;
	if (!(regb & 0x04)) {
		sec = bcd(sec);
		min = bcd(min);
		hour = bcd(hour);
		day = bcd(day);
		mon = bcd(mon);
		year = bcd(year);
	}
	if (!(regb & 0x02) && pm)
		hour = (hour % 12) + 12;

	boot_epoch = days_from_civil(2000 + year, mon, day) * 86400 +
	    hour * 3600 + min * 60 + sec;
}

void clock_realtime(struct __k_timespec *ts)
{
	uint64_t t = ticks;

	ts->tv_sec = boot_epoch + t / HZ;
	ts->tv_nsec = (t % HZ) * NSEC_PER_TICK;
	ts->__pad = 0;
}

long sys_clock_gettime(int clk, struct __k_timespec *uts)
{
	struct __k_timespec ts = { 0 };
	uint64_t t = ticks;

	switch (clk) {
	case CLOCK_REALTIME:
		clock_realtime(&ts);
		break;
	case CLOCK_MONOTONIC:
	case CLOCK_BOOTTIME:
		ts.tv_sec = t / HZ;
		ts.tv_nsec = (t % HZ) * NSEC_PER_TICK;
		break;
	case CLOCK_PROCESS_CPUTIME_ID: {
		uint32_t cpu = current->utime + current->stime;
		ts.tv_sec = cpu / HZ;
		ts.tv_nsec = (cpu % HZ) * NSEC_PER_TICK;
		break;
	}
	default:
		return -EINVAL;
	}
	return copy_to_user(uts, &ts, sizeof(ts));
}

long sys_nanosleep(const struct __k_timespec *ureq, struct __k_timespec *urem)
{
	struct __k_timespec req;
	uint64_t start = ticks, deadline;
	int err;

	if (copy_from_user(&req, ureq, sizeof(req)))
		return -EFAULT;
	if (req.tv_sec < 0 || req.tv_nsec < 0 || req.tv_nsec >= NSEC_PER_SEC)
		return -EINVAL;

	/* Round up, and add a tick since we may be partway through one. */
	deadline = start + (uint64_t)req.tv_sec * HZ +
	    (req.tv_nsec + NSEC_PER_TICK - 1) / NSEC_PER_TICK + 1;
	err = sleep_until(deadline);
	if (!err)
		return 0;

	if (urem) {
		uint64_t left = deadline > ticks ? deadline - ticks : 0;
		struct __k_timespec rem = {
			.tv_sec = left / HZ,
			.tv_nsec = (left % HZ) * NSEC_PER_TICK,
		};
		if (copy_to_user(urem, &rem, sizeof(rem)))
			return -EFAULT;
	}
	return -ERESTARTNOHAND;
}
