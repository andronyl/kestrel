/* SPDX-License-Identifier: BSD-2-Clause */
#include <errno.h>
#include <time.h>

#include "internal.h"
#include "pthread_impl.h"

#define FUTEX_WAIT_PRIVATE	128
#define FUTEX_WAKE_PRIVATE	129

/* Returns 0, or EAGAIN / ETIMEDOUT / EINTR (not through errno). */
int __futex_wait(volatile int *addr, int val, const struct timespec *rel)
{
	long r = __syscall4(SYS_futex, (long)addr, FUTEX_WAIT_PRIVATE, val,
	    (long)rel);

	return r < 0 ? (int)-r : 0;
}

int __futex_wake(volatile int *addr, int n)
{
	return __syscall3(SYS_futex, (long)addr, FUTEX_WAKE_PRIVATE, n);
}

int __rel_timeout(clockid_t clk, const struct timespec *abs,
    struct timespec *rel)
{
	struct timespec now;

	if (abs->tv_nsec < 0 || abs->tv_nsec >= 1000000000)
		return EINVAL;
	clock_gettime(clk, &now);
	rel->tv_sec = abs->tv_sec - now.tv_sec;
	rel->tv_nsec = abs->tv_nsec - now.tv_nsec;
	if (rel->tv_nsec < 0) {
		rel->tv_nsec += 1000000000;
		rel->tv_sec--;
	}
	return rel->tv_sec < 0 ? ETIMEDOUT : 0;
}

/*
 * A lock word: 0 free, 1 held, 2 held with waiters.  The usual
 * three-state futex lock.
 */
void __lock(volatile int *l)
{
	int c = __sync_val_compare_and_swap(l, 0, 1);

	if (c == 0)
		return;
	if (c != 2)
		c = __atomic_exchange_n(l, 2, __ATOMIC_ACQUIRE);
	while (c != 0) {
		__futex_wait(l, 2, NULL);
		c = __atomic_exchange_n(l, 2, __ATOMIC_ACQUIRE);
	}
}

void __unlock(volatile int *l)
{
	if (__atomic_exchange_n(l, 0, __ATOMIC_RELEASE) == 2)
		__futex_wake(l, 1);
}
