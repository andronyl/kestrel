/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * Only the C locale is implemented.  Requests for it under any of its
 * names, or for the environment's choice when that is C, succeed;
 * anything else fails, as setlocale() should for an unknown locale.
 */
#include <errno.h>
#include <limits.h>
#include <stdbool.h>
#include <locale.h>
#include <stdlib.h>
#include <string.h>

#include "internal.h"

/* Multibyte conversions use UTF-8 when set (wchar.c). */
bool __ctype_utf8;

static bool is_c(const char *name)
{
	return !strcmp(name, "C") || !strcmp(name, "POSIX");
}

static bool is_c_utf8(const char *name)
{
	return !strcmp(name, "C.UTF-8") || !strcmp(name, "C.utf8") ||
	    !strcmp(name, "en_US.UTF-8") || !strcmp(name, "POSIX.UTF-8");
}

/* The locale "" names: LC_ALL, then the category variable, then LANG. */
static const char *from_environment(int category)
{
	static const char *const names[] = {
		"LC_CTYPE", "LC_NUMERIC", "LC_TIME", "LC_COLLATE",
		"LC_MONETARY", "LC_MESSAGES",
	};
	const char *v = getenv("LC_ALL");

	if ((!v || !*v) && category < LC_ALL)
		v = getenv(names[category]);
	if (!v || !*v)
		v = getenv("LANG");
	return v && *v ? v : "C";
}

char *setlocale(int category, const char *locale)
{
	if (category < 0 || category > LC_ALL)
		return NULL;
	if (!locale)
		return __ctype_utf8 && (category == LC_CTYPE ||
		    category == LC_ALL) ? "C.UTF-8" : "C";
	if (!*locale)
		locale = from_environment(category);
	bool utf8 = is_c_utf8(locale);
	if (!utf8 && !is_c(locale))
		return NULL;
	/* Only the character encoding differs between C and C.UTF-8. */
	if (category == LC_CTYPE || category == LC_ALL)
		__ctype_utf8 = utf8;
	return utf8 ? "C.UTF-8" : "C";
}

/*
 * Locale objects.  Both locales are static objects, so there is nothing
 * to allocate.  A thread's uselocale() choice is remembered, but the
 * character functions follow the global locale.
 */
struct __locale {
	bool	utf8;
};

static struct __locale c_locale = { false }, utf8_locale = { true };

locale_t newlocale(int mask, const char *name, locale_t base)
{
	(void)base;
	if (mask & ~LC_ALL_MASK) {
		errno = EINVAL;
		return NULL;
	}
	if (!*name)
		name = from_environment(LC_CTYPE);
	if (is_c_utf8(name))
		return &utf8_locale;
	if (is_c(name))
		return &c_locale;
	errno = ENOENT;
	return NULL;
}

/* For nl_langinfo_l(NL_LOCALE_NAME(category), loc). */
const char *__locale_name(locale_t loc, int category)
{
	if (loc == LC_GLOBAL_LOCALE)
		return setlocale(category, NULL);
	return loc->utf8 ? "C.UTF-8" : "C";
}

bool __locale_utf8(locale_t loc)
{
	return loc == LC_GLOBAL_LOCALE ? __ctype_utf8 : loc->utf8;
}

locale_t duplocale(locale_t loc)
{
	if (loc == LC_GLOBAL_LOCALE)
		return __ctype_utf8 ? &utf8_locale : &c_locale;
	return loc;
}

void freelocale(locale_t loc)
{
	(void)loc;
}

locale_t uselocale(locale_t loc)
{
	static __thread locale_t current = LC_GLOBAL_LOCALE;
	locale_t old = current;

	if (loc)
		current = loc;
	return old;
}

struct lconv *localeconv(void)
{
	static struct lconv c = {
		.decimal_point = ".", .thousands_sep = "", .grouping = "",
		.int_curr_symbol = "", .currency_symbol = "",
		.mon_decimal_point = "", .mon_thousands_sep = "",
		.mon_grouping = "", .positive_sign = "", .negative_sign = "",
		.int_frac_digits = CHAR_MAX, .frac_digits = CHAR_MAX,
		.p_cs_precedes = CHAR_MAX, .p_sep_by_space = CHAR_MAX,
		.n_cs_precedes = CHAR_MAX, .n_sep_by_space = CHAR_MAX,
		.p_sign_posn = CHAR_MAX, .n_sign_posn = CHAR_MAX,
		.int_p_cs_precedes = CHAR_MAX, .int_p_sep_by_space = CHAR_MAX,
		.int_n_cs_precedes = CHAR_MAX, .int_n_sep_by_space = CHAR_MAX,
		.int_p_sign_posn = CHAR_MAX, .int_n_sign_posn = CHAR_MAX,
	};

	return &c;
}
