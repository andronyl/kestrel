/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _LANGINFO_H
#define _LANGINFO_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#include <locale.h>
#include <nl_types.h>

#define CODESET		0
#define D_T_FMT		1
#define D_FMT		2
#define T_FMT		3
#define T_FMT_AMPM	4
#define AM_STR		5
#define PM_STR		6
#define DAY_1		7	/* DAY_1 ... DAY_7: Sunday first */
#define ABDAY_1		14
#define MON_1		21	/* MON_1 ... MON_12 */
#define ABMON_1		33
#define ERA		45
#define ERA_D_FMT	46
#define ALT_DIGITS	47
#define ERA_D_T_FMT	48
#define ERA_T_FMT	49
#define RADIXCHAR	50
#define THOUSEP		51
#define YESEXPR		52
#define NOEXPR		53
#define CRNCYSTR	54

#define DAY_2	(DAY_1 + 1)
#define DAY_3	(DAY_1 + 2)
#define DAY_4	(DAY_1 + 3)
#define DAY_5	(DAY_1 + 4)
#define DAY_6	(DAY_1 + 5)
#define DAY_7	(DAY_1 + 6)
#define ABDAY_2	(ABDAY_1 + 1)
#define ABDAY_3	(ABDAY_1 + 2)
#define ABDAY_4	(ABDAY_1 + 3)
#define ABDAY_5	(ABDAY_1 + 4)
#define ABDAY_6	(ABDAY_1 + 5)
#define ABDAY_7	(ABDAY_1 + 6)
#define MON_2	(MON_1 + 1)
#define MON_3	(MON_1 + 2)
#define MON_4	(MON_1 + 3)
#define MON_5	(MON_1 + 4)
#define MON_6	(MON_1 + 5)
#define MON_7	(MON_1 + 6)
#define MON_8	(MON_1 + 7)
#define MON_9	(MON_1 + 8)
#define MON_10	(MON_1 + 9)
#define MON_11	(MON_1 + 10)
#define MON_12	(MON_1 + 11)
#define ABMON_2	(ABMON_1 + 1)
#define ABMON_3	(ABMON_1 + 2)
#define ABMON_4	(ABMON_1 + 3)
#define ABMON_5	(ABMON_1 + 4)
#define ABMON_6	(ABMON_1 + 5)
#define ABMON_7	(ABMON_1 + 6)
#define ABMON_8	(ABMON_1 + 7)
#define ABMON_9	(ABMON_1 + 8)
#define ABMON_10 (ABMON_1 + 9)
#define ABMON_11 (ABMON_1 + 10)
#define ABMON_12 (ABMON_1 + 11)

/* The name of the locale a category is set to, as musl spells it. */
#define NL_LOCALE_NAME(category)	(((category) << 16) | 0xffff)

char *nl_langinfo(nl_item item);
char *nl_langinfo_l(nl_item item, locale_t loc);

__END_DECLS

#endif
