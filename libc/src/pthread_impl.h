/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _PTHREAD_IMPL_H
#define _PTHREAD_IMPL_H

#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>

/*
 * The thread control block, at the thread pointer (%gs base).  The first
 * words follow the i386 System V TLS ABI and the layout other C libraries
 * use there, so compiled code that reads %gs:0 (the thread pointer) or
 * %gs:0x14 (the stack protector canary) finds what it expects.  The
 * thread's static TLS block sits just below.
 */
struct __pthread {
	struct __pthread *self;		/* 0x00 */
	void		**dtv;		/* 0x04: dynamic TLS vector */
	struct __pthread *self2;	/* 0x08 */
	int		multiple_threads; /* 0x0c */
	uintptr_t	sysinfo;	/* 0x10 */
	uintptr_t	stack_guard;	/* 0x14 */
	uintptr_t	pointer_guard;	/* 0x18 */

	int		errno_val;
	pid_t		tid;
	volatile int	exit_word;	/* tid until the kernel clears it */
	volatile int	state;
	void		*(*start)(void *);
	void		*arg;
	void		*result;
	void		*map;		/* stack, TLS and this block */
	size_t		map_size;
	void		*stack;		/* lowest usable stack address */
	size_t		stack_size;
	struct __ptcleanup *cleanup;
	int		cancel_state;
	volatile int	canceled;
	char		name[16];
	void		*specific[PTHREAD_KEYS_MAX];
	struct __pthread *dead_next;	/* reclaim list */
};

enum { T_JOINABLE, T_DETACHED, T_EXITING, T_JOINED };

static inline struct __pthread *__self(void)
{
	struct __pthread *t;

	__asm__("movl %%gs:0, %0" : "=r"(t));
	return t;
}

/* futex.c */
int __futex_wait(volatile int *addr, int val, const struct timespec *rel);
int __futex_wake(volatile int *addr, int n);
/* Remaining time until an absolute deadline; ETIMEDOUT if already past. */
int __rel_timeout(clockid_t clk, const struct timespec *abs,
    struct timespec *rel);

/* A small internal lock for libc itself (malloc, thread lists). */
void __lock(volatile int *l);
void __unlock(volatile int *l);

/* thread.c */
void __init_tls(uintptr_t *auxv);
void __run_key_destructors(struct __pthread *t);
extern volatile int __malloc_lock;

#endif
