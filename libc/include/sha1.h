/* SPDX-License-Identifier: BSD-2-Clause */
/* SHA-1 (FIPS 180-4), with the interface BSD libcs provide. */
#ifndef _SHA1_H
#define _SHA1_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#include <stddef.h>
#include <stdint.h>

#define SHA1_BLOCK_LENGTH		64
#define SHA1_DIGEST_LENGTH		20
#define SHA1_DIGEST_STRING_LENGTH	41

typedef struct {
	uint32_t	state[5];
	uint64_t	count;		/* bytes hashed */
	uint8_t		buffer[SHA1_BLOCK_LENGTH];
} SHA1_CTX;

void SHA1Init(SHA1_CTX *ctx);
void SHA1Update(SHA1_CTX *ctx, const void *data, size_t len);
void SHA1Final(uint8_t digest[SHA1_DIGEST_LENGTH], SHA1_CTX *ctx);

__END_DECLS

#endif
