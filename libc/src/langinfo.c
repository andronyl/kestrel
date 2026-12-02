/* SPDX-License-Identifier: BSD-2-Clause */
/* Locale information: the POSIX locale's, with the codeset of LC_CTYPE. */
#include <langinfo.h>
#include <stdbool.h>

#include "internal.h"

extern bool __ctype_utf8;

static const char *const days[] = {
	"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday",
	"Saturday",
};
static const char *const abdays[] = {
	"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat",
};
static const char *const months[] = {
	"January", "February", "March", "April", "May", "June", "July",
	"August", "September", "October", "November", "December",
};
static const char *const abmonths[] = {
	"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct",
	"Nov", "Dec",
};

char *nl_langinfo(nl_item item)
{
	const char *s;

	if (item >= DAY_1 && item < DAY_1 + 7)
		return (char *)days[item - DAY_1];
	if (item >= ABDAY_1 && item < ABDAY_1 + 7)
		return (char *)abdays[item - ABDAY_1];
	if (item >= MON_1 && item < MON_1 + 12)
		return (char *)months[item - MON_1];
	if (item >= ABMON_1 && item < ABMON_1 + 12)
		return (char *)abmonths[item - ABMON_1];
	switch (item) {
	case CODESET:	s = __ctype_utf8 ? "UTF-8" : "ANSI_X3.4-1968"; break;
	case D_T_FMT:	s = "%a %b %e %H:%M:%S %Y"; break;
	case D_FMT:	s = "%m/%d/%y"; break;
	case T_FMT:	s = "%H:%M:%S"; break;
	case T_FMT_AMPM: s = "%I:%M:%S %p"; break;
	case AM_STR:	s = "AM"; break;
	case PM_STR:	s = "PM"; break;
	case RADIXCHAR:	s = "."; break;
	case YESEXPR:	s = "^[yY]"; break;
	case NOEXPR:	s = "^[nN]"; break;
	case CRNCYSTR:	s = "-"; break;
	default:	s = ""; break;
	}
	return (char *)s;
}

char *nl_langinfo_l(nl_item item, locale_t loc)
{
	/* As musl: the name of the locale a category of loc is set to. */
	if ((item & 0xffff) == 0xffff)
		return (char *)__locale_name(loc, item >> 16);
	if (item == CODESET)
		return __locale_utf8(loc) ? "UTF-8" : "ANSI_X3.4-1968";
	return nl_langinfo(item);
}
