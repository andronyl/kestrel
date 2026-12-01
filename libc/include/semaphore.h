/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _SEMAPHORE_H
#define _SEMAPHORE_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#include <fcntl.h>
#include <time.h>

typedef struct {
	volatile int	__value;
	volatile int	__waiters;
} sem_t;

#define SEM_FAILED	((sem_t *)0)
#define SEM_VALUE_MAX	0x7fffffff

int sem_init(sem_t *s, int pshared, unsigned value);
int sem_destroy(sem_t *s);
int sem_wait(sem_t *s);
int sem_trywait(sem_t *s);
int sem_timedwait(sem_t *restrict s, const struct timespec *restrict abstime);
int sem_post(sem_t *s);
int sem_getvalue(sem_t *restrict s, int *restrict value);
sem_t *sem_open(const char *name, int oflag, ...);
int sem_close(sem_t *s);
int sem_unlink(const char *name);

__END_DECLS

#endif
