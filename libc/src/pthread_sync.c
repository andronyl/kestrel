/* SPDX-License-Identifier: BSD-2-Clause */
/* Mutexes, condition variables, read-write locks, barriers, semaphores. */
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <semaphore.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#include "pthread_impl.h"

/* Mutexes: the lock word is the three-state futex lock of futex.c. */

int pthread_mutex_init(pthread_mutex_t *restrict m,
    const pthread_mutexattr_t *restrict attr)
{
	memset(m, 0, sizeof(*m));
	m->__type = attr ? attr->__type : PTHREAD_MUTEX_NORMAL;
	return 0;
}

int pthread_mutex_destroy(pthread_mutex_t *m)
{
	return m->__lock ? EBUSY : 0;
}

static int lock_word(pthread_mutex_t *m, const struct timespec *abstime)
{
	volatile int *l = &m->__lock;
	int c = __sync_val_compare_and_swap(l, 0, 1);

	if (c == 0)
		return 0;
	if (c != 2)
		c = __atomic_exchange_n(l, 2, __ATOMIC_ACQUIRE);
	while (c != 0) {
		struct timespec rel;
		if (abstime) {
			int err = __rel_timeout(CLOCK_REALTIME, abstime, &rel);
			if (err)
				return err;
		}
		__futex_wait(l, 2, abstime ? &rel : NULL);
		c = __atomic_exchange_n(l, 2, __ATOMIC_ACQUIRE);
	}
	return 0;
}

static int mutex_lock(pthread_mutex_t *m, const struct timespec *abstime)
{
	pid_t me = __self()->tid;
	int err;

	if (m->__type != PTHREAD_MUTEX_NORMAL && m->__owner == me) {
		if (m->__type == PTHREAD_MUTEX_ERRORCHECK)
			return EDEADLK;
		if (m->__count == INT_MAX)
			return EAGAIN;
		m->__count++;
		return 0;
	}
	if ((err = lock_word(m, abstime)) != 0)
		return err;
	m->__owner = me;
	m->__count = 1;
	return 0;
}

int pthread_mutex_lock(pthread_mutex_t *m)
{
	return mutex_lock(m, NULL);
}

int pthread_mutex_timedlock(pthread_mutex_t *restrict m,
    const struct timespec *restrict abstime)
{
	return mutex_lock(m, abstime);
}

int pthread_mutex_trylock(pthread_mutex_t *m)
{
	pid_t me = __self()->tid;

	if (m->__type == PTHREAD_MUTEX_RECURSIVE && m->__owner == me) {
		m->__count++;
		return 0;
	}
	if (__sync_val_compare_and_swap(&m->__lock, 0, 1) != 0)
		return EBUSY;
	m->__owner = me;
	m->__count = 1;
	return 0;
}

int pthread_mutex_unlock(pthread_mutex_t *m)
{
	if (m->__type != PTHREAD_MUTEX_NORMAL) {
		if (m->__owner != __self()->tid)
			return EPERM;
		if (--m->__count > 0)
			return 0;
	}
	m->__owner = 0;
	if (__atomic_exchange_n(&m->__lock, 0, __ATOMIC_RELEASE) == 2)
		__futex_wake(&m->__lock, 1);
	return 0;
}

int pthread_mutex_consistent(pthread_mutex_t *m)
{
	(void)m;
	return EINVAL;		/* robust mutexes are not supported */
}

int pthread_mutexattr_init(pthread_mutexattr_t *a)
{
	memset(a, 0, sizeof(*a));
	return 0;
}

int pthread_mutexattr_destroy(pthread_mutexattr_t *a)
{
	(void)a;
	return 0;
}

int pthread_mutexattr_gettype(const pthread_mutexattr_t *restrict a,
    int *restrict type)
{
	*type = a->__type;
	return 0;
}

int pthread_mutexattr_settype(pthread_mutexattr_t *a, int type)
{
	if (type < PTHREAD_MUTEX_NORMAL || type > PTHREAD_MUTEX_ERRORCHECK)
		return EINVAL;
	a->__type = type;
	return 0;
}

int pthread_mutexattr_getpshared(const pthread_mutexattr_t *restrict a,
    int *restrict v)
{
	*v = a->__pshared;
	return 0;
}

/*
 * Process-shared works too: futexes are keyed by physical address.  A
 * recursive or error-checking mutex identifies its owner by thread id.
 */
int pthread_mutexattr_setpshared(pthread_mutexattr_t *a, int v)
{
	if (v != PTHREAD_PROCESS_PRIVATE && v != PTHREAD_PROCESS_SHARED)
		return EINVAL;
	a->__pshared = v;
	return 0;
}

int pthread_mutexattr_getrobust(const pthread_mutexattr_t *restrict a,
    int *restrict v)
{
	*v = a->__robust;
	return 0;
}

int pthread_mutexattr_setrobust(pthread_mutexattr_t *a, int v)
{
	if (v == PTHREAD_MUTEX_ROBUST)
		return ENOTSUP;
	a->__robust = v;
	return 0;
}

int pthread_mutexattr_getprotocol(const pthread_mutexattr_t *restrict a,
    int *restrict v)
{
	*v = a->__protocol;
	return 0;
}

int pthread_mutexattr_setprotocol(pthread_mutexattr_t *a, int v)
{
	if (v != PTHREAD_PRIO_NONE)
		return ENOTSUP;
	a->__protocol = v;
	return 0;
}

/*
 * Condition variables: a sequence number that every signal bumps.  A
 * waiter notes it, unlocks, and sleeps until it changes.  Waking more
 * than asked for is allowed, so signal and broadcast differ only in how
 * many sleepers they wake.
 */

int pthread_cond_init(pthread_cond_t *restrict c,
    const pthread_condattr_t *restrict attr)
{
	c->__seq = 0;
	c->__clock = attr ? attr->__clock : CLOCK_REALTIME;
	return 0;
}

int pthread_cond_destroy(pthread_cond_t *c)
{
	(void)c;
	return 0;
}

int pthread_cond_timedwait(pthread_cond_t *restrict c,
    pthread_mutex_t *restrict m, const struct timespec *restrict abstime)
{
	int seq = c->__seq, err = 0;
	struct timespec rel;

	if (abstime && (err = __rel_timeout(c->__clock, abstime, &rel)) != 0)
		return err;

	/* Keep a recursive mutex's depth across the wait. */
	int count = m->__count;
	m->__count = 1;
	pthread_mutex_unlock(m);
	err = __futex_wait(&c->__seq, seq, abstime ? &rel : NULL);

	/* Relock as contended: other waiters may be queued behind us. */
	volatile int *l = &m->__lock;
	while (__atomic_exchange_n(l, 2, __ATOMIC_ACQUIRE) != 0)
		__futex_wait(l, 2, NULL);
	m->__owner = __self()->tid;
	m->__count = count;
	return err == ETIMEDOUT ? ETIMEDOUT : 0;
}

int pthread_cond_wait(pthread_cond_t *restrict c, pthread_mutex_t *restrict m)
{
	return pthread_cond_timedwait(c, m, NULL);
}

int pthread_cond_signal(pthread_cond_t *c)
{
	__atomic_fetch_add(&c->__seq, 1, __ATOMIC_SEQ_CST);
	__futex_wake(&c->__seq, 1);
	return 0;
}

int pthread_cond_broadcast(pthread_cond_t *c)
{
	__atomic_fetch_add(&c->__seq, 1, __ATOMIC_SEQ_CST);
	__futex_wake(&c->__seq, INT_MAX);
	return 0;
}

int pthread_condattr_init(pthread_condattr_t *a)
{
	a->__clock = CLOCK_REALTIME;
	a->__pshared = 0;
	return 0;
}

int pthread_condattr_destroy(pthread_condattr_t *a)
{
	(void)a;
	return 0;
}

int pthread_condattr_getclock(const pthread_condattr_t *restrict a,
    clockid_t *restrict clk)
{
	*clk = a->__clock;
	return 0;
}

int pthread_condattr_setclock(pthread_condattr_t *a, clockid_t clk)
{
	if (clk != CLOCK_REALTIME && clk != CLOCK_MONOTONIC)
		return EINVAL;
	a->__clock = clk;
	return 0;
}

int pthread_condattr_getpshared(const pthread_condattr_t *restrict a,
    int *restrict v)
{
	*v = a->__pshared;
	return 0;
}

int pthread_condattr_setpshared(pthread_condattr_t *a, int v)
{
	a->__pshared = v;
	return 0;
}

/* Read-write locks, preferring writers so that they cannot starve. */

int pthread_rwlock_init(pthread_rwlock_t *restrict l,
    const pthread_rwlockattr_t *restrict attr)
{
	(void)attr;
	memset(l, 0, sizeof(*l));
	return 0;
}

int pthread_rwlock_destroy(pthread_rwlock_t *l)
{
	return l->__readers || l->__writer ? EBUSY : 0;
}

static int rdlock(pthread_rwlock_t *l, const struct timespec *abs, bool try)
{
	int err = 0;

	pthread_mutex_lock(&l->__m);
	while (l->__writer || l->__waiting) {
		if (try) {
			err = EBUSY;
			break;
		}
		if ((err = pthread_cond_timedwait(&l->__c, &l->__m, abs)))
			break;
	}
	if (!err)
		l->__readers++;
	pthread_mutex_unlock(&l->__m);
	return err;
}

static int wrlock(pthread_rwlock_t *l, const struct timespec *abs, bool try)
{
	int err = 0;

	pthread_mutex_lock(&l->__m);
	l->__waiting++;
	while (l->__writer || l->__readers) {
		if (try) {
			err = EBUSY;
			break;
		}
		if ((err = pthread_cond_timedwait(&l->__c, &l->__m, abs)))
			break;
	}
	l->__waiting--;
	if (!err)
		l->__writer = __self()->tid;
	else
		pthread_cond_broadcast(&l->__c);
	pthread_mutex_unlock(&l->__m);
	return err;
}

int pthread_rwlock_rdlock(pthread_rwlock_t *l)
{
	return rdlock(l, NULL, false);
}

int pthread_rwlock_tryrdlock(pthread_rwlock_t *l)
{
	return rdlock(l, NULL, true);
}

int pthread_rwlock_timedrdlock(pthread_rwlock_t *restrict l,
    const struct timespec *restrict abstime)
{
	return rdlock(l, abstime, false);
}

int pthread_rwlock_wrlock(pthread_rwlock_t *l)
{
	return wrlock(l, NULL, false);
}

int pthread_rwlock_trywrlock(pthread_rwlock_t *l)
{
	return wrlock(l, NULL, true);
}

int pthread_rwlock_timedwrlock(pthread_rwlock_t *restrict l,
    const struct timespec *restrict abstime)
{
	return wrlock(l, abstime, false);
}

int pthread_rwlock_unlock(pthread_rwlock_t *l)
{
	pthread_mutex_lock(&l->__m);
	if (l->__writer)
		l->__writer = 0;
	else if (l->__readers)
		l->__readers--;
	pthread_cond_broadcast(&l->__c);
	pthread_mutex_unlock(&l->__m);
	return 0;
}

int pthread_rwlockattr_init(pthread_rwlockattr_t *a)
{
	a->__pshared = 0;
	return 0;
}

int pthread_rwlockattr_destroy(pthread_rwlockattr_t *a)
{
	(void)a;
	return 0;
}

int pthread_rwlockattr_getpshared(const pthread_rwlockattr_t *restrict a,
    int *restrict v)
{
	*v = a->__pshared;
	return 0;
}

int pthread_rwlockattr_setpshared(pthread_rwlockattr_t *a, int v)
{
	a->__pshared = v;
	return 0;
}

/* Spin locks.  On one CPU spinning is pointless, so they yield. */

int pthread_spin_init(pthread_spinlock_t *s, int pshared)
{
	(void)pshared;
	*s = 0;
	return 0;
}

int pthread_spin_destroy(pthread_spinlock_t *s)
{
	(void)s;
	return 0;
}

int pthread_spin_lock(pthread_spinlock_t *s)
{
	while (__atomic_exchange_n(s, 1, __ATOMIC_ACQUIRE))
		sched_yield();
	return 0;
}

int pthread_spin_trylock(pthread_spinlock_t *s)
{
	return __atomic_exchange_n(s, 1, __ATOMIC_ACQUIRE) ? EBUSY : 0;
}

int pthread_spin_unlock(pthread_spinlock_t *s)
{
	__atomic_store_n(s, 0, __ATOMIC_RELEASE);
	return 0;
}

/* Barriers */

int pthread_barrier_init(pthread_barrier_t *restrict b,
    const pthread_barrierattr_t *restrict attr, unsigned count)
{
	(void)attr;
	if (count == 0)
		return EINVAL;
	memset(b, 0, sizeof(*b));
	b->__count = count;
	return 0;
}

int pthread_barrier_destroy(pthread_barrier_t *b)
{
	return b->__waiting ? EBUSY : 0;
}

int pthread_barrier_wait(pthread_barrier_t *b)
{
	pthread_mutex_lock(&b->__m);
	unsigned cycle = b->__cycle;
	if (++b->__waiting == b->__count) {
		b->__waiting = 0;
		b->__cycle++;
		pthread_cond_broadcast(&b->__c);
		pthread_mutex_unlock(&b->__m);
		return PTHREAD_BARRIER_SERIAL_THREAD;
	}
	while (cycle == b->__cycle)
		pthread_cond_wait(&b->__c, &b->__m);
	pthread_mutex_unlock(&b->__m);
	return 0;
}

int pthread_barrierattr_init(pthread_barrierattr_t *a)
{
	a->__pshared = 0;
	return 0;
}

int pthread_barrierattr_destroy(pthread_barrierattr_t *a)
{
	(void)a;
	return 0;
}

int pthread_barrierattr_getpshared(const pthread_barrierattr_t *restrict a,
    int *restrict v)
{
	*v = a->__pshared;
	return 0;
}

int pthread_barrierattr_setpshared(pthread_barrierattr_t *a, int v)
{
	a->__pshared = v;
	return 0;
}

/* Semaphores */

int sem_init(sem_t *s, int pshared, unsigned value)
{
	(void)pshared;
	if (value > SEM_VALUE_MAX) {
		errno = EINVAL;
		return -1;
	}
	s->__value = value;
	s->__waiters = 0;
	return 0;
}

int sem_destroy(sem_t *s)
{
	(void)s;
	return 0;
}

int sem_trywait(sem_t *s)
{
	int v;

	while ((v = s->__value) > 0)
		if (__sync_bool_compare_and_swap(&s->__value, v, v - 1))
			return 0;
	errno = EAGAIN;
	return -1;
}

int sem_timedwait(sem_t *restrict s, const struct timespec *restrict abstime)
{
	for (;;) {
		if (sem_trywait(s) == 0)
			return 0;
		struct timespec rel;
		if (abstime) {
			int err = __rel_timeout(CLOCK_REALTIME, abstime, &rel);
			if (err) {
				errno = err;
				return -1;
			}
		}
		__atomic_fetch_add(&s->__waiters, 1, __ATOMIC_SEQ_CST);
		int err = __futex_wait(&s->__value, 0, abstime ? &rel : NULL);
		__atomic_fetch_sub(&s->__waiters, 1, __ATOMIC_SEQ_CST);
		if (err == EINTR || err == ETIMEDOUT) {
			errno = err;
			return -1;
		}
	}
}

int sem_wait(sem_t *s)
{
	return sem_timedwait(s, NULL);
}

int sem_post(sem_t *s)
{
	int v;

	do {
		v = s->__value;
		if (v == SEM_VALUE_MAX) {
			errno = EOVERFLOW;
			return -1;
		}
	} while (!__sync_bool_compare_and_swap(&s->__value, v, v + 1));
	if (s->__waiters)
		__futex_wake(&s->__value, 1);
	return 0;
}

int sem_getvalue(sem_t *restrict s, int *restrict value)
{
	*value = s->__value;
	return 0;
}

/* Named semaphores are shared memory objects holding a sem_t. */
sem_t *sem_open(const char *name, int oflag, ...)
{
	unsigned value = 0;
	mode_t mode = 0;
	int fd;

	if (oflag & O_CREAT) {
		va_list ap;
		va_start(ap, oflag);
		mode = va_arg(ap, mode_t);
		value = va_arg(ap, unsigned);
		va_end(ap);
	}
	if ((fd = shm_open(name, (oflag & (O_CREAT | O_EXCL)) | O_RDWR,
	    mode)) < 0)
		return SEM_FAILED;
	off_t size = lseek(fd, 0, SEEK_END);
	if (size == 0 && ftruncate(fd, sizeof(sem_t)) < 0) {
		close(fd);
		return SEM_FAILED;
	}
	sem_t *s = mmap(NULL, sizeof(sem_t), PROT_READ | PROT_WRITE,
	    MAP_SHARED, fd, 0);
	close(fd);
	if (s == MAP_FAILED)
		return SEM_FAILED;
	if (size == 0)
		sem_init(s, 1, value);
	return s;
}

int sem_close(sem_t *s)
{
	return munmap(s, sizeof(sem_t));
}

int sem_unlink(const char *name)
{
	return shm_unlink(name);
}
