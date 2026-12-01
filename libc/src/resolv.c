/* SPDX-License-Identifier: BSD-2-Clause */
/* The DNS resolver without a network, and DNS name decoding. */
#include <errno.h>
#include <netdb.h>
#include <resolv.h>
#include <string.h>

struct __res_state _res;

int res_ninit(res_state state)
{
	memset(state, 0, sizeof(*state));
	state->retrans = 5;
	state->retry = 2;
	state->options = RES_INIT | RES_DEFAULT;
	return 0;
}

int res_init(void)
{
	return res_ninit(&_res);
}

void res_nclose(res_state state)
{
	(void)state;
}

void res_ndestroy(res_state state)
{
	(void)state;
}

int res_nquery(res_state state, const char *name, int class, int type,
    unsigned char *answer, int anslen)
{
	(void)name, (void)class, (void)type, (void)answer, (void)anslen;
	state->res_h_errno = h_errno = TRY_AGAIN;	/* no name server */
	errno = ECONNREFUSED;
	return -1;
}

int res_nsearch(res_state state, const char *name, int class, int type,
    unsigned char *answer, int anslen)
{
	return res_nquery(state, name, class, type, answer, anslen);
}

int res_query(const char *name, int class, int type, unsigned char *answer,
    int anslen)
{
	return res_nquery(&_res, name, class, type, answer, anslen);
}

int res_search(const char *name, int class, int type,
    unsigned char *answer, int anslen)
{
	return res_nquery(&_res, name, class, type, answer, anslen);
}

/*
 * Expand a possibly compressed domain name at src in the message
 * [msg, eom) into dotted text.  Returns the bytes src occupies.
 */
int dn_expand(const unsigned char *msg, const unsigned char *eom,
    const unsigned char *src, char *dst, int dstsize)
{
	const unsigned char *p = src;
	int len = -1, out = 0, hops = 0;

	if (p >= eom || dstsize < 1)
		return -1;
	for (;;) {
		if (p >= eom)
			return -1;
		unsigned c = *p;
		if ((c & 0xc0) == 0xc0) {
			if (p + 1 >= eom || ++hops > 64)
				return -1;
			if (len < 0)
				len = p + 2 - src;
			p = msg + ((c & 0x3f) << 8 | p[1]);
			continue;
		}
		if (c & 0xc0)
			return -1;
		p++;
		if (c == 0)
			break;
		if (p + c > eom || out + (int)c + 2 > dstsize)
			return -1;
		if (out)
			dst[out++] = '.';
		memcpy(dst + out, p, c);
		out += c;
		p += c;
	}
	if (out == 0)
		dst[out++] = '.';
	dst[out] = '\0';
	return len < 0 ? (int)(p - src) : len;
}

int dn_skipname(const unsigned char *src, const unsigned char *eom)
{
	const unsigned char *p = src;

	while (p < eom) {
		unsigned c = *p;
		if ((c & 0xc0) == 0xc0)
			return p + 2 <= eom ? (int)(p + 2 - src) : -1;
		if (c & 0xc0)
			return -1;
		p += 1 + c;
		if (c == 0)
			return p - src;
	}
	return -1;
}
