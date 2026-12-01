/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * iconv: decode the input to Unicode code points, encode them again.
 * A "//IGNORE" suffix on the target skips what cannot be converted;
 * "//TRANSLIT" turns it into '?'.
 */
#include <errno.h>
#include <iconv.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

enum charset {
	CS_UTF8, CS_ASCII, CS_LATIN1, CS_CP1252,
	CS_UTF16LE, CS_UTF16BE, CS_UTF16,	/* UTF16: BOM, else BE */
	CS_UTF32LE, CS_UTF32BE, CS_UTF32,
};

struct __iconv {
	enum charset	from, to;
	bool		ignore, translit;
	bool		bom_seen;	/* UTF-16/32 input: byte order known */
	bool		from_le;
	bool		bom_written;
};

static const struct { const char *name; enum charset cs; } names[] = {
	{ "UTF-8", CS_UTF8 }, { "UTF8", CS_UTF8 },
	{ "ASCII", CS_ASCII }, { "US-ASCII", CS_ASCII },
	{ "ANSI_X3.4-1968", CS_ASCII }, { "646", CS_ASCII },
	{ "ISO-8859-1", CS_LATIN1 }, { "ISO8859-1", CS_LATIN1 },
	{ "ISO_8859-1", CS_LATIN1 }, { "LATIN1", CS_LATIN1 },
	{ "L1", CS_LATIN1 }, { "CP819", CS_LATIN1 },
	{ "WINDOWS-1252", CS_CP1252 }, { "CP1252", CS_CP1252 },
	{ "UTF-16LE", CS_UTF16LE }, { "UTF-16BE", CS_UTF16BE },
	{ "UTF-16", CS_UTF16 }, { "UTF16", CS_UTF16 },
	{ "UCS-2LE", CS_UTF16LE }, { "UCS-2BE", CS_UTF16BE },
	{ "UCS-2", CS_UTF16 },
	{ "UTF-32LE", CS_UTF32LE }, { "UTF-32BE", CS_UTF32BE },
	{ "UTF-32", CS_UTF32 }, { "UCS-4LE", CS_UTF32LE },
	{ "UCS-4BE", CS_UTF32BE }, { "UCS-4", CS_UTF32 },
	{ "WCHAR_T", CS_UTF32LE },
};

/* Windows-1252's 0x80-0x9f; 0 marks an unassigned byte. */
static const uint16_t cp1252_high[32] = {
	0x20ac, 0, 0x201a, 0x0192, 0x201e, 0x2026, 0x2020, 0x2021,
	0x02c6, 0x2030, 0x0160, 0x2039, 0x0152, 0, 0x017d, 0,
	0, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014,
	0x02dc, 0x2122, 0x0161, 0x203a, 0x0153, 0, 0x017e, 0x0178,
};

static int lookup(const char *name, enum charset *cs, bool *ignore,
    bool *translit)
{
	char buf[32];
	size_t len = strcspn(name, "/");

	if (len >= sizeof(buf))
		return -1;
	memcpy(buf, name, len);
	buf[len] = '\0';
	if (ignore)
		*ignore = strstr(name, "//IGNORE") != NULL;
	if (translit)
		*translit = strstr(name, "//TRANSLIT") != NULL;
	if (!*buf) {
		*cs = CS_UTF8;		/* "" is the locale's: UTF-8 here */
		return 0;
	}
	for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
		if (!strcasecmp(buf, names[i].name)) {
			*cs = names[i].cs;
			return 0;
		}
	}
	return -1;
}

iconv_t iconv_open(const char *to, const char *from)
{
	struct __iconv *cd = calloc(1, sizeof(*cd));

	if (!cd)
		return (iconv_t)-1;
	if (lookup(to, &cd->to, &cd->ignore, &cd->translit) < 0 ||
	    lookup(from, &cd->from, NULL, NULL) < 0) {
		free(cd);
		errno = EINVAL;
		return (iconv_t)-1;
	}
	return cd;
}

int iconv_close(iconv_t cd)
{
	free(cd);
	return 0;
}

#define DECODE_ILLEGAL	(-1)	/* EILSEQ */
#define DECODE_SHORT	(-2)	/* EINVAL: input ends mid-character */

static uint32_t get16(const unsigned char *p, bool le)
{
	return le ? (uint32_t)p[0] | p[1] << 8 : (uint32_t)p[0] << 8 | p[1];
}

static uint32_t get32(const unsigned char *p, bool le)
{
	return le ? (uint32_t)p[0] | (uint32_t)p[1] << 8 |
	    (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24 :
	    (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 |
	    (uint32_t)p[2] << 8 | p[3];
}

/* Decode one character; returns the bytes used, or DECODE_*. */
static int decode(struct __iconv *cd, const unsigned char *p, size_t n,
    uint32_t *cp)
{
	switch (cd->from) {
	case CS_UTF8: {
		unsigned c = p[0];
		int len;
		uint32_t min;
		if (c < 0x80) {
			*cp = c;
			return 1;
		}
		if (c >= 0xc2 && c <= 0xdf)
			len = 2, *cp = c & 0x1f, min = 0x80;
		else if (c >= 0xe0 && c <= 0xef)
			len = 3, *cp = c & 0x0f, min = 0x800;
		else if (c >= 0xf0 && c <= 0xf4)
			len = 4, *cp = c & 0x07, min = 0x10000;
		else
			return DECODE_ILLEGAL;
		for (int i = 1; i < len; i++) {
			if ((size_t)i >= n)
				return DECODE_SHORT;
			if ((p[i] & 0xc0) != 0x80)
				return DECODE_ILLEGAL;
			*cp = *cp << 6 | (p[i] & 0x3f);
		}
		if (*cp < min || *cp > 0x10ffff ||
		    (*cp >= 0xd800 && *cp <= 0xdfff))
			return DECODE_ILLEGAL;
		return len;
	}
	case CS_ASCII:
		if (p[0] >= 0x80)
			return DECODE_ILLEGAL;
		*cp = p[0];
		return 1;
	case CS_LATIN1:
		*cp = p[0];
		return 1;
	case CS_CP1252:
		*cp = p[0];
		if (p[0] >= 0x80 && p[0] < 0xa0 &&
		    !(*cp = cp1252_high[p[0] - 0x80]))
			return DECODE_ILLEGAL;
		return 1;
	case CS_UTF16:
	case CS_UTF16LE:
	case CS_UTF16BE: {
		int bom = 0;
		bool le = cd->from == CS_UTF16LE;
		if (n < 2)
			return DECODE_SHORT;
		if (cd->from == CS_UTF16) {
			if (!cd->bom_seen) {
				cd->bom_seen = true;
				if (p[0] == 0xff && p[1] == 0xfe)
					cd->from_le = true, bom = 2;
				else if (p[0] == 0xfe && p[1] == 0xff)
					bom = 2;
			}
			le = cd->from_le;
			if (bom) {
				p += 2;
				n -= 2;
				if (n < 2)
					return DECODE_SHORT;
			}
		}
		uint32_t u = get16(p, le);
		if (u >= 0xdc00 && u <= 0xdfff)
			return DECODE_ILLEGAL;
		if (u >= 0xd800 && u <= 0xdbff) {
			if (n < 4)
				return DECODE_SHORT;
			uint32_t lo = get16(p + 2, le);
			if (lo < 0xdc00 || lo > 0xdfff)
				return DECODE_ILLEGAL;
			*cp = 0x10000 + ((u - 0xd800) << 10) + (lo - 0xdc00);
			return bom + 4;
		}
		*cp = u;
		return bom + 2;
	}
	case CS_UTF32:
	case CS_UTF32LE:
	case CS_UTF32BE: {
		int bom = 0;
		bool le = cd->from == CS_UTF32LE;
		if (n < 4)
			return DECODE_SHORT;
		if (cd->from == CS_UTF32) {
			if (!cd->bom_seen) {
				cd->bom_seen = true;
				if (get32(p, true) == 0xfeff)
					cd->from_le = true, bom = 4;
				else if (get32(p, false) == 0xfeff)
					bom = 4;
			}
			le = cd->from_le;
			if (bom) {
				p += 4;
				n -= 4;
				if (n < 4)
					return DECODE_SHORT;
			}
		}
		*cp = get32(p, le);
		if (*cp > 0x10ffff || (*cp >= 0xd800 && *cp <= 0xdfff))
			return DECODE_ILLEGAL;
		return bom + 4;
	}
	}
	return DECODE_ILLEGAL;
}

/* Encode one character; returns the bytes written, 0 if it does not fit,
 * or -1 if the target cannot represent it. */
static int encode(struct __iconv *cd, uint32_t cp, unsigned char *o,
    size_t n)
{
	switch (cd->to) {
	case CS_UTF8:
		if (cp < 0x80) {
			if (n < 1)
				return 0;
			o[0] = cp;
			return 1;
		}
		if (cp < 0x800) {
			if (n < 2)
				return 0;
			o[0] = 0xc0 | cp >> 6;
			o[1] = 0x80 | (cp & 0x3f);
			return 2;
		}
		if (cp < 0x10000) {
			if (n < 3)
				return 0;
			o[0] = 0xe0 | cp >> 12;
			o[1] = 0x80 | ((cp >> 6) & 0x3f);
			o[2] = 0x80 | (cp & 0x3f);
			return 3;
		}
		if (n < 4)
			return 0;
		o[0] = 0xf0 | cp >> 18;
		o[1] = 0x80 | ((cp >> 12) & 0x3f);
		o[2] = 0x80 | ((cp >> 6) & 0x3f);
		o[3] = 0x80 | (cp & 0x3f);
		return 4;
	case CS_ASCII:
	case CS_LATIN1:
	case CS_CP1252: {
		unsigned limit = cd->to == CS_ASCII ? 0x80 : 0x100;
		int byte = -1;
		if (cp < limit && !(cd->to == CS_CP1252 && cp >= 0x80 &&
		    cp < 0xa0))
			byte = cp;
		else if (cd->to == CS_CP1252)
			for (int i = 0; i < 32; i++)
				if (cp1252_high[i] == cp && cp)
					byte = 0x80 + i;
		if (byte < 0)
			return -1;
		if (n < 1)
			return 0;
		o[0] = byte;
		return 1;
	}
	case CS_UTF16:
	case CS_UTF16LE:
	case CS_UTF16BE: {
		bool le = cd->to == CS_UTF16LE;
		int units = cp >= 0x10000 ? 2 : 1;
		uint16_t u[2] = { cp, 0 };
		if (units == 2) {
			u[0] = 0xd800 + ((cp - 0x10000) >> 10);
			u[1] = 0xdc00 + ((cp - 0x10000) & 0x3ff);
		}
		if (n < (size_t)units * 2)
			return 0;
		for (int i = 0; i < units; i++) {
			o[2 * i + (le ? 0 : 1)] = u[i] & 0xff;
			o[2 * i + (le ? 1 : 0)] = u[i] >> 8;
		}
		return units * 2;
	}
	case CS_UTF32:
	case CS_UTF32LE:
	case CS_UTF32BE: {
		bool le = cd->to == CS_UTF32LE;
		if (n < 4)
			return 0;
		for (int i = 0; i < 4; i++)
			o[le ? i : 3 - i] = cp >> (8 * i);
		return 4;
	}
	}
	return -1;
}

size_t iconv(iconv_t cd, char **restrict in, size_t *restrict inleft,
    char **restrict out, size_t *restrict outleft)
{
	size_t irreversible = 0;

	/* No input: reset the shift state (there is none to write). */
	if (!in || !*in) {
		cd->bom_seen = false;
		cd->bom_written = false;
		return 0;
	}
	while (*inleft) {
		uint32_t cp;
		int used = decode(cd, (unsigned char *)*in, *inleft, &cp);
		if (used == DECODE_SHORT) {
			errno = EINVAL;
			return (size_t)-1;
		}
		if (used == DECODE_ILLEGAL) {
			if (!cd->ignore) {
				errno = EILSEQ;
				return (size_t)-1;
			}
			(*in)++;
			(*inleft)--;
			irreversible++;
			continue;
		}
		int wrote = encode(cd, cp, (unsigned char *)*out, *outleft);
		if (wrote < 0) {
			if (cd->translit)
				wrote = encode(cd, '?', (unsigned char *)*out,
				    *outleft);
			else if (cd->ignore)
				wrote = -2;
			else {
				errno = EILSEQ;
				return (size_t)-1;
			}
			irreversible++;
		}
		if (wrote == 0) {
			errno = E2BIG;
			return (size_t)-1;
		}
		if (wrote > 0) {
			*out += wrote;
			*outleft -= wrote;
		}
		*in += used;
		*inleft -= used;
	}
	return irreversible;
}
