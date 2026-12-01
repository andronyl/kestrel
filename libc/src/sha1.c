/* SPDX-License-Identifier: BSD-2-Clause */
/* SHA-1, written from FIPS 180-4, section 6.1. */
#include <sha1.h>
#include <string.h>

static uint32_t rol(uint32_t x, int n)
{
	return x << n | x >> (32 - n);
}

static void block(uint32_t h[5], const uint8_t *p)
{
	uint32_t w[80], a, b, c, d, e;

	for (int t = 0; t < 16; t++)
		w[t] = (uint32_t)p[4 * t] << 24 | (uint32_t)p[4 * t + 1] << 16 |
		    (uint32_t)p[4 * t + 2] << 8 | p[4 * t + 3];
	for (int t = 16; t < 80; t++)
		w[t] = rol(w[t - 3] ^ w[t - 8] ^ w[t - 14] ^ w[t - 16], 1);

	a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
	for (int t = 0; t < 80; t++) {
		uint32_t f, k;
		if (t < 20) {
			f = (b & c) | (~b & d);
			k = 0x5a827999;
		} else if (t < 40) {
			f = b ^ c ^ d;
			k = 0x6ed9eba1;
		} else if (t < 60) {
			f = (b & c) | (b & d) | (c & d);
			k = 0x8f1bbcdc;
		} else {
			f = b ^ c ^ d;
			k = 0xca62c1d6;
		}
		uint32_t tmp = rol(a, 5) + f + e + k + w[t];
		e = d;
		d = c;
		c = rol(b, 30);
		b = a;
		a = tmp;
	}
	h[0] += a, h[1] += b, h[2] += c, h[3] += d, h[4] += e;
}

void SHA1Init(SHA1_CTX *ctx)
{
	static const uint32_t init[5] = {
		0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476, 0xc3d2e1f0,
	};

	memcpy(ctx->state, init, sizeof(init));
	ctx->count = 0;
}

void SHA1Update(SHA1_CTX *ctx, const void *data, size_t len)
{
	const uint8_t *p = data;
	size_t have = ctx->count % SHA1_BLOCK_LENGTH;

	ctx->count += len;
	if (have) {
		size_t n = SHA1_BLOCK_LENGTH - have;
		if (n > len)
			n = len;
		memcpy(ctx->buffer + have, p, n);
		p += n;
		len -= n;
		if (have + n < SHA1_BLOCK_LENGTH)
			return;
		block(ctx->state, ctx->buffer);
	}
	for (; len >= SHA1_BLOCK_LENGTH; p += SHA1_BLOCK_LENGTH,
	    len -= SHA1_BLOCK_LENGTH)
		block(ctx->state, p);
	memcpy(ctx->buffer, p, len);
}

void SHA1Final(uint8_t digest[SHA1_DIGEST_LENGTH], SHA1_CTX *ctx)
{
	uint64_t bits = ctx->count * 8;
	uint8_t pad[SHA1_BLOCK_LENGTH + 8] = { 0x80 };
	size_t have = ctx->count % SHA1_BLOCK_LENGTH;
	size_t padlen = (have < 56 ? 56 : 120) - have;

	for (int i = 0; i < 8; i++)
		pad[padlen + i] = bits >> (56 - 8 * i);
	SHA1Update(ctx, pad, padlen + 8);
	for (int i = 0; i < 5; i++) {
		digest[4 * i] = ctx->state[i] >> 24;
		digest[4 * i + 1] = ctx->state[i] >> 16;
		digest[4 * i + 2] = ctx->state[i] >> 8;
		digest[4 * i + 3] = ctx->state[i];
	}
	memset(ctx, 0, sizeof(*ctx));
}
