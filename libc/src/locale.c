/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * Only the C locale is implemented.  Requests for it under any of its
 * names, or for the environment's choice when that is C, succeed;
 * anything else fails, as setlocale() should for an unknown locale.
 */
#include <limits.h>
#include <stdbool.h>
#include <locale.h>
#include <stdlib.h>
#include <string.h>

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
