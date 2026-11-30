/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * Wide character classes, case mapping and display width.
 *
 * ASCII is classified exactly.  Beyond it, compact range tables cover
 * the Latin, Greek, Cyrillic, Armenian, Hebrew and Arabic letters, the
 * CJK ideographs, kana and Hangul, Unicode spaces, combining marks and
 * the double-width blocks (including emoji).  Case mapping covers Latin
 * (with Latin-1, Extended-A and Extended Additional), Greek, Cyrillic,
 * Armenian and fullwidth Latin.  Code points outside these are
 * printable but belong to no letter class.
 */
#include <ctype.h>
#include <stdbool.h>
#include <string.h>
#include <wctype.h>

struct range {
	unsigned lo, hi;
};

static bool in(const struct range *r, size_t n, unsigned c)
{
	size_t lo = 0, hi = n;

	while (lo < hi) {
		size_t mid = (lo + hi) / 2;
		if (c < r[mid].lo)
			hi = mid;
		else if (c > r[mid].hi)
			lo = mid + 1;
		else
			return true;
	}
	return false;
}

#define IN(table, c)	in(table, sizeof(table) / sizeof(table[0]), c)

static const struct range letters[] = {
	{ 0x41, 0x5a }, { 0x61, 0x7a }, { 0xaa, 0xaa }, { 0xb5, 0xb5 },
	{ 0xba, 0xba }, { 0xc0, 0xd6 }, { 0xd8, 0xf6 }, { 0xf8, 0x2c1 },
	{ 0x2c6, 0x2d1 }, { 0x2e0, 0x2e4 }, { 0x370, 0x374 }, { 0x376, 0x377 },
	{ 0x37a, 0x37d }, { 0x37f, 0x37f }, { 0x386, 0x386 }, { 0x388, 0x3ff },
	{ 0x400, 0x481 }, { 0x48a, 0x52f }, { 0x531, 0x556 }, { 0x560, 0x588 },
	{ 0x5d0, 0x5ea }, { 0x620, 0x64a }, { 0x671, 0x6d3 }, { 0x904, 0x939 },
	{ 0xe01, 0xe30 }, { 0x10a0, 0x10ff }, { 0x1100, 0x11ff },
	{ 0x1e00, 0x1fbc }, { 0x2c00, 0x2ce4 }, { 0x3041, 0x3096 },
	{ 0x30a1, 0x30fa }, { 0x3400, 0x4dbf }, { 0x4e00, 0x9fff },
	{ 0xac00, 0xd7a3 }, { 0xf900, 0xfaff }, { 0xff21, 0xff3a },
	{ 0xff41, 0xff5a }, { 0x20000, 0x2fffd },
};

static const struct range spaces[] = {
	{ 0x09, 0x0d }, { 0x20, 0x20 }, { 0x85, 0x85 }, { 0x1680, 0x1680 },
	{ 0x2000, 0x2006 }, { 0x2008, 0x200a }, { 0x2028, 0x2029 },
	{ 0x205f, 0x205f }, { 0x3000, 0x3000 },
};

static const struct range combining[] = {
	{ 0x300, 0x36f }, { 0x483, 0x489 }, { 0x591, 0x5bd }, { 0x5bf, 0x5bf },
	{ 0x5c1, 0x5c2 }, { 0x5c4, 0x5c5 }, { 0x5c7, 0x5c7 }, { 0x610, 0x61a },
	{ 0x64b, 0x65f }, { 0x670, 0x670 }, { 0x6d6, 0x6dc }, { 0x93a, 0x93c },
	{ 0x941, 0x948 }, { 0x94d, 0x94d }, { 0xe31, 0xe31 }, { 0xe34, 0xe3a },
	{ 0xe47, 0xe4e }, { 0x1ab0, 0x1aff }, { 0x1dc0, 0x1dff },
	{ 0x200b, 0x200f }, { 0x20d0, 0x20ff }, { 0x302a, 0x302d },
	{ 0x3099, 0x309a }, { 0xfe00, 0xfe0f }, { 0xfe20, 0xfe2f },
	{ 0x1f3fb, 0x1f3ff }, { 0xe0100, 0xe01ef },
};

static const struct range wide[] = {
	{ 0x1100, 0x115f }, { 0x231a, 0x231b }, { 0x2329, 0x232a },
	{ 0x23e9, 0x23ec }, { 0x25fd, 0x25fe }, { 0x2614, 0x2615 },
	{ 0x2648, 0x2653 }, { 0x26a1, 0x26a1 }, { 0x26bd, 0x26be },
	{ 0x26c4, 0x26c5 }, { 0x26d4, 0x26d4 }, { 0x26ea, 0x26ea },
	{ 0x26f2, 0x26f5 }, { 0x26fa, 0x26fd }, { 0x2705, 0x2705 },
	{ 0x270a, 0x270b }, { 0x2728, 0x2728 }, { 0x274c, 0x274c },
	{ 0x2753, 0x2755 }, { 0x2757, 0x2757 }, { 0x2795, 0x2797 },
	{ 0x27b0, 0x27b0 }, { 0x27bf, 0x27bf }, { 0x2b1b, 0x2b1c },
	{ 0x2b50, 0x2b50 }, { 0x2b55, 0x2b55 }, { 0x2e80, 0x303e },
	{ 0x3041, 0x33ff }, { 0x3400, 0x4dbf }, { 0x4e00, 0x9fff },
	{ 0xa000, 0xa4cf }, { 0xa960, 0xa97f }, { 0xac00, 0xd7a3 },
	{ 0xf900, 0xfaff }, { 0xfe10, 0xfe19 }, { 0xfe30, 0xfe6f },
	{ 0xff00, 0xff60 }, { 0xffe0, 0xffe6 }, { 0x16fe0, 0x18cff },
	{ 0x1b000, 0x1b2ff }, { 0x1f004, 0x1f004 }, { 0x1f0cf, 0x1f0cf },
	{ 0x1f18e, 0x1f18e }, { 0x1f191, 0x1f19a }, { 0x1f200, 0x1f251 },
	{ 0x1f300, 0x1f64f }, { 0x1f680, 0x1f6ff }, { 0x1f7e0, 0x1f7eb },
	{ 0x1f90c, 0x1f9ff }, { 0x1fa70, 0x1faff }, { 0x20000, 0x3fffd },
};

static bool valid(unsigned c)
{
	return c <= 0x10ffff && !(c >= 0xd800 && c <= 0xdfff) &&
	    (c & 0xfffe) != 0xfffe;
}

int iswcntrl(wint_t c)
{
	return (c >= 0 && c < 0x20) || (c >= 0x7f && c <= 0x9f) ||
	    c == 0x2028 || c == 0x2029;
}

int iswdigit(wint_t c) { return c >= '0' && c <= '9'; }
int iswxdigit(wint_t c) { return c >= 0 && c < 0x80 && isxdigit(c); }
int iswspace(wint_t c) { return c >= 0 && IN(spaces, (unsigned)c); }

int iswblank(wint_t c)
{
	return c == ' ' || c == '\t' || (c >= 0x80 && iswspace(c) &&
	    c != 0x85 && c != 0x2028 && c != 0x2029);
}

int iswalpha(wint_t c) { return c >= 0 && IN(letters, (unsigned)c); }
int iswalnum(wint_t c) { return iswalpha(c) || iswdigit(c); }

int iswprint(wint_t c)
{
	return c >= 0 && valid(c) && !iswcntrl(c);
}

int iswgraph(wint_t c) { return iswprint(c) && !iswspace(c); }
int iswpunct(wint_t c) { return iswgraph(c) && !iswalnum(c); }

/* Case pairs: [lo, hi] maps by adding delta; step 2 for alternating. */
struct case_map {
	unsigned lo, hi;
	int delta;
	int step;
};

/* Upper -> lower. */
static const struct case_map to_lower[] = {
	{ 0x41, 0x5a, 32, 1 },	{ 0xc0, 0xd6, 32, 1 },	{ 0xd8, 0xde, 32, 1 },
	{ 0x100, 0x12e, 1, 2 },	{ 0x132, 0x136, 1, 2 },	{ 0x139, 0x147, 1, 2 },
	{ 0x14a, 0x176, 1, 2 },	{ 0x178, 0x178, -121, 1 }, { 0x179, 0x17d, 1, 2 },
	{ 0x386, 0x386, 38, 1 }, { 0x388, 0x38a, 37, 1 }, { 0x391, 0x3a1, 32, 1 },
	{ 0x3a3, 0x3ab, 32, 1 }, { 0x400, 0x40f, 80, 1 }, { 0x410, 0x42f, 32, 1 },
	{ 0x460, 0x480, 1, 2 },	{ 0x48a, 0x4be, 1, 2 },	{ 0x4d0, 0x52e, 1, 2 },
	{ 0x531, 0x556, 48, 1 }, { 0x1e00, 0x1e94, 1, 2 }, { 0x1ea0, 0x1efe, 1, 2 },
	{ 0xff21, 0xff3a, 32, 1 },
};

static wint_t map_case(wint_t c, bool lower)
{
	for (size_t i = 0; i < sizeof(to_lower) / sizeof(to_lower[0]); i++) {
		const struct case_map *m = &to_lower[i];
		unsigned src_lo = lower ? m->lo : m->lo + m->delta;
		unsigned src_hi = lower ? m->hi : m->hi + m->delta;
		if ((unsigned)c < src_lo || (unsigned)c > src_hi)
			continue;
		if ((c - src_lo) % m->step)
			continue;
		return lower ? c + m->delta : c - m->delta;
	}
	if (!lower && c == 0x3c2)
		return 0x3a3;	/* final sigma */
	return c;
}

wint_t towlower(wint_t c) { return c < 0 ? c : map_case(c, true); }
wint_t towupper(wint_t c) { return c < 0 ? c : map_case(c, false); }

int iswupper(wint_t c) { return towlower(c) != c; }
int iswlower(wint_t c) { return towupper(c) != c || c == 0xdf; }

static const char *const class_names[] = {
	"alnum", "alpha", "blank", "cntrl", "digit", "graph", "lower",
	"print", "punct", "space", "upper", "xdigit", NULL,
};

static int (*const class_fns[])(wint_t) = {
	iswalnum, iswalpha, iswblank, iswcntrl, iswdigit, iswgraph, iswlower,
	iswprint, iswpunct, iswspace, iswupper, iswxdigit,
};

wctype_t wctype(const char *name)
{
	for (int i = 0; class_names[i]; i++)
		if (strcmp(name, class_names[i]) == 0)
			return i + 1;
	return 0;
}

int iswctype(wint_t c, wctype_t t)
{
	if (t < 1 || t > (int)(sizeof(class_fns) / sizeof(class_fns[0])))
		return 0;
	return class_fns[t - 1](c);
}

wctrans_t wctrans(const char *name)
{
	if (strcmp(name, "tolower") == 0)
		return 1;
	if (strcmp(name, "toupper") == 0)
		return 2;
	return 0;
}

wint_t towctrans(wint_t c, wctrans_t t)
{
	return t == 1 ? towlower(c) : t == 2 ? towupper(c) : c;
}

int wcwidth(wchar_t c)
{
	if (c == 0)
		return 0;
	if (c < 0 || iswcntrl(c) || !valid(c))
		return -1;
	if (c < 0x300)
		return 1;
	if (IN(combining, (unsigned)c))
		return 0;
	return IN(wide, (unsigned)c) ? 2 : 1;
}

int wcswidth(const wchar_t *s, size_t n)
{
	int w = 0;

	for (size_t i = 0; i < n && s[i]; i++) {
		int cw = wcwidth(s[i]);
		if (cw < 0)
			return -1;
		w += cw;
	}
	return w;
}
