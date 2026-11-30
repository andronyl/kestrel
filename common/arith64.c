/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * 64-bit division helpers that the compiler emits calls to on i386.
 * Normally these come from libgcc or compiler-rt; we provide our own so
 * that the kernel and libc depend on nothing but the compiler itself.
 */
#include <stdint.h>

uint64_t __udivmoddi4(uint64_t n, uint64_t d, uint64_t *rem);
uint64_t __udivdi3(uint64_t n, uint64_t d);
uint64_t __umoddi3(uint64_t n, uint64_t d);
int64_t __divdi3(int64_t n, int64_t d);
int64_t __moddi3(int64_t n, int64_t d);

uint64_t __udivmoddi4(uint64_t n, uint64_t d, uint64_t *rem)
{
	uint64_t q = 0;

	if (d == 0) {
		/* Mirror the hardware: dividing by zero traps. */
		volatile uint32_t zero = 0;
		return 1 / zero;
	}

	/* Fast path when both fit in 32 bits. */
	if ((n >> 32) == 0 && (d >> 32) == 0) {
		uint32_t n32 = n, d32 = d;
		if (rem)
			*rem = n32 % d32;
		return n32 / d32;
	}

	/* Shift-and-subtract, starting at the top set bit of n. */
	int shift = __builtin_clzll(d) - (n ? __builtin_clzll(n) : 64);
	if (shift < 0) {
		if (rem)
			*rem = n;
		return 0;
	}
	d <<= shift;
	for (; shift >= 0; shift--, d >>= 1) {
		q <<= 1;
		if (n >= d) {
			n -= d;
			q |= 1;
		}
	}
	if (rem)
		*rem = n;
	return q;
}

uint64_t __udivdi3(uint64_t n, uint64_t d)
{
	return __udivmoddi4(n, d, 0);
}

uint64_t __umoddi3(uint64_t n, uint64_t d)
{
	uint64_t r;

	__udivmoddi4(n, d, &r);
	return r;
}

int64_t __divdi3(int64_t n, int64_t d)
{
	uint64_t un = n < 0 ? -(uint64_t)n : (uint64_t)n;
	uint64_t ud = d < 0 ? -(uint64_t)d : (uint64_t)d;
	uint64_t q = __udivmoddi4(un, ud, 0);

	return ((n < 0) != (d < 0)) ? -(int64_t)q : (int64_t)q;
}

int64_t __moddi3(int64_t n, int64_t d)
{
	uint64_t un = n < 0 ? -(uint64_t)n : (uint64_t)n;
	uint64_t ud = d < 0 ? -(uint64_t)d : (uint64_t)d;
	uint64_t r;

	__udivmoddi4(un, ud, &r);
	return n < 0 ? -(int64_t)r : (int64_t)r;
}
