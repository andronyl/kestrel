/* SPDX-License-Identifier: BSD-2-Clause */
/* Internet address conversion.  Pure functions: no network needed. */
#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

const struct in6_addr in6addr_any = { { { 0 } } };
const struct in6_addr in6addr_loopback = {
	{ { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1 } }
};

static int pton4(const char *s, unsigned char out[4])
{
	for (int i = 0; i < 4; i++) {
		if (!isdigit((unsigned char)*s))
			return 0;
		unsigned v = 0;
		int digits = 0;
		for (; isdigit((unsigned char)*s); s++, digits++)
			v = v * 10 + (*s - '0');
		/* No leading zeros, no more than 255. */
		if (v > 255 || digits > 3 || (digits > 1 && s[-digits] == '0'))
			return 0;
		out[i] = v;
		if (i < 3 && *s++ != '.')
			return 0;
	}
	return *s == '\0';
}

static int hexval(char c)
{
	return isdigit((unsigned char)c) ? c - '0' :
	    isxdigit((unsigned char)c) ? (c | 32) - 'a' + 10 : -1;
}

static int pton6(const char *s, unsigned char out[16])
{
	uint16_t words[8];
	int n = 0, gap = -1;

	if (s[0] == ':') {
		if (s[1] != ':')
			return 0;
		s++;
	}
	while (*s && n < 8) {
		if (*s == ':') {
			if (gap >= 0)
				return 0;	/* only one "::" */
			gap = n;
			s++;
			continue;
		}
		/* An embedded IPv4 address ends the string. */
		if (strchr(s, '.') && !strchr(s, ':')) {
			unsigned char v4[4];
			if (n > 6 || !pton4(s, v4))
				return 0;
			words[n++] = v4[0] << 8 | v4[1];
			words[n++] = v4[2] << 8 | v4[3];
			s += strlen(s);
			break;
		}
		unsigned v = 0;
		int digits = 0;
		for (; hexval(*s) >= 0; s++, digits++)
			v = v << 4 | hexval(*s);
		if (!digits || digits > 4)
			return 0;
		words[n++] = v;
		if (*s == ':') {
			s++;
			if (!*s)
				return 0;
		} else if (*s) {
			return 0;
		}
	}
	if (*s || (gap < 0 && n != 8) || (gap >= 0 && n == 8))
		return 0;
	memset(out, 0, 16);
	int tail = gap < 0 ? 0 : n - gap;
	int head = n - tail;
	for (int i = 0; i < head; i++) {
		out[2 * i] = words[i] >> 8;
		out[2 * i + 1] = words[i] & 0xff;
	}
	for (int i = 0; i < tail; i++) {
		int at = 8 - tail + i;
		out[2 * at] = words[head + i] >> 8;
		out[2 * at + 1] = words[head + i] & 0xff;
	}
	return 1;
}

int inet_pton(int af, const char *restrict src, void *restrict dst)
{
	if (af == AF_INET)
		return pton4(src, dst);
	if (af == AF_INET6)
		return pton6(src, dst);
	errno = EAFNOSUPPORT;
	return -1;
}

const char *inet_ntop(int af, const void *restrict src, char *restrict dst,
    socklen_t size)
{
	const unsigned char *a = src;
	char buf[INET6_ADDRSTRLEN];

	if (af == AF_INET) {
		snprintf(buf, sizeof(buf), "%u.%u.%u.%u", a[0], a[1], a[2], a[3]);
	} else if (af == AF_INET6) {
		/* Compress the longest run of two or more zero words. */
		int best = -1, best_len = 0;
		for (int i = 0; i < 8;) {
			int j = i;
			while (j < 8 && !a[2 * j] && !a[2 * j + 1])
				j++;
			if (j - i > best_len && j - i >= 2) {
				best = i;
				best_len = j - i;
			}
			i = j > i ? j : i + 1;
		}
		char *p = buf;
		for (int i = 0; i < 8; i++) {
			if (i == best) {
				p += sprintf(p, "::");
				i += best_len - 1;
				continue;
			}
			if (i && i != best + best_len)
				*p++ = ':';
			p += sprintf(p, "%x", a[2 * i] << 8 | a[2 * i + 1]);
		}
		*p = '\0';
	} else {
		errno = EAFNOSUPPORT;
		return NULL;
	}
	if (strlen(buf) + 1 > size) {
		errno = ENOSPC;
		return NULL;
	}
	return strcpy(dst, buf);
}

int inet_aton(const char *s, struct in_addr *in)
{
	return pton4(s, (unsigned char *)&in->s_addr);
}

in_addr_t inet_addr(const char *s)
{
	struct in_addr in;

	return inet_aton(s, &in) ? in.s_addr : INADDR_NONE;
}

char *inet_ntoa(struct in_addr in)
{
	static char buf[INET_ADDRSTRLEN];

	return (char *)inet_ntop(AF_INET, &in, buf, sizeof(buf));
}
