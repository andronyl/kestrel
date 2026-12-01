/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * POSIX threads.  Each thread is a kernel thread (thread_create), with
 * its own stack, thread pointer (%gs) and errno.  Synchronisation is
 * built on futexes.
 */
#ifndef _PTHREAD_H
#define _PTHREAD_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#include <sched.h>
#include <signal.h>
#include <sys/types.h>
#include <time.h>

#define PTHREAD_CREATE_JOINABLE		0
#define PTHREAD_CREATE_DETACHED		1

#define PTHREAD_MUTEX_NORMAL		0
#define PTHREAD_MUTEX_RECURSIVE		1
#define PTHREAD_MUTEX_ERRORCHECK	2
#define PTHREAD_MUTEX_DEFAULT		PTHREAD_MUTEX_NORMAL
#define PTHREAD_MUTEX_STALLED		0
#define PTHREAD_MUTEX_ROBUST		1

#define PTHREAD_PROCESS_PRIVATE		0
#define PTHREAD_PROCESS_SHARED		1

#define PTHREAD_INHERIT_SCHED		0
#define PTHREAD_EXPLICIT_SCHED		1
#define PTHREAD_SCOPE_SYSTEM		0
#define PTHREAD_SCOPE_PROCESS		1
#define PTHREAD_PRIO_NONE		0
#define PTHREAD_PRIO_INHERIT		1
#define PTHREAD_PRIO_PROTECT		2

#define PTHREAD_CANCEL_ENABLE		0
#define PTHREAD_CANCEL_DISABLE		1
#define PTHREAD_CANCEL_DEFERRED		0
#define PTHREAD_CANCEL_ASYNCHRONOUS	1
#define PTHREAD_CANCELED		((void *)-1)

#define PTHREAD_BARRIER_SERIAL_THREAD	(-1)
#define PTHREAD_ONCE_INIT		0
#define PTHREAD_KEYS_MAX		128
#define PTHREAD_DESTRUCTOR_ITERATIONS	4
#define PTHREAD_STACK_MIN		16384
#define PTHREAD_THREADS_MAX		256

#define PTHREAD_MUTEX_INITIALIZER	{ 0, PTHREAD_MUTEX_NORMAL, 0, 0 }
#define PTHREAD_RECURSIVE_MUTEX_INITIALIZER_NP \
	{ 0, PTHREAD_MUTEX_RECURSIVE, 0, 0 }
#define PTHREAD_COND_INITIALIZER	{ 0, CLOCK_REALTIME }
#define PTHREAD_RWLOCK_INITIALIZER \
	{ PTHREAD_MUTEX_INITIALIZER, PTHREAD_COND_INITIALIZER, 0, 0, 0 }

int pthread_create(pthread_t *restrict t, const pthread_attr_t *restrict attr,
    void *(*start)(void *), void *restrict arg);
int pthread_join(pthread_t t, void **result);
int pthread_detach(pthread_t t);
_Noreturn void pthread_exit(void *result);
pthread_t pthread_self(void);
int pthread_equal(pthread_t a, pthread_t b);
int pthread_once(pthread_once_t *once, void (*fn)(void));
int pthread_atfork(void (*prepare)(void), void (*parent)(void),
    void (*child)(void));
int pthread_kill(pthread_t t, int sig);
int pthread_sigmask(int how, const sigset_t *restrict set,
    sigset_t *restrict old);
int pthread_cancel(pthread_t t);
int pthread_setcancelstate(int state, int *old);
int pthread_setcanceltype(int type, int *old);
void pthread_testcancel(void);
int pthread_getconcurrency(void);
int pthread_setconcurrency(int level);
int pthread_getschedparam(pthread_t t, int *restrict policy,
    struct sched_param *restrict param);
int pthread_setschedparam(pthread_t t, int policy,
    const struct sched_param *param);
int pthread_setschedprio(pthread_t t, int prio);
int pthread_getcpuclockid(pthread_t t, clockid_t *clk);
int pthread_setname_np(pthread_t t, const char *name);
int pthread_getname_np(pthread_t t, char *name, size_t len);

int pthread_attr_init(pthread_attr_t *a);
int pthread_attr_destroy(pthread_attr_t *a);
int pthread_attr_getdetachstate(const pthread_attr_t *a, int *s);
int pthread_attr_setdetachstate(pthread_attr_t *a, int s);
int pthread_attr_getstacksize(const pthread_attr_t *restrict a,
    size_t *restrict size);
int pthread_attr_setstacksize(pthread_attr_t *a, size_t size);
int pthread_attr_getstack(const pthread_attr_t *restrict a,
    void **restrict addr, size_t *restrict size);
int pthread_attr_setstack(pthread_attr_t *a, void *addr, size_t size);
int pthread_attr_getguardsize(const pthread_attr_t *restrict a,
    size_t *restrict size);
int pthread_attr_setguardsize(pthread_attr_t *a, size_t size);
int pthread_attr_getinheritsched(const pthread_attr_t *restrict a,
    int *restrict v);
int pthread_attr_setinheritsched(pthread_attr_t *a, int v);
int pthread_attr_getschedpolicy(const pthread_attr_t *restrict a,
    int *restrict v);
int pthread_attr_setschedpolicy(pthread_attr_t *a, int v);
int pthread_attr_getschedparam(const pthread_attr_t *restrict a,
    struct sched_param *restrict p);
int pthread_attr_setschedparam(pthread_attr_t *restrict a,
    const struct sched_param *restrict p);
int pthread_attr_getscope(const pthread_attr_t *restrict a, int *restrict v);
int pthread_attr_setscope(pthread_attr_t *a, int v);
int pthread_getattr_np(pthread_t t, pthread_attr_t *a);

int pthread_mutex_init(pthread_mutex_t *restrict m,
    const pthread_mutexattr_t *restrict attr);
int pthread_mutex_destroy(pthread_mutex_t *m);
int pthread_mutex_lock(pthread_mutex_t *m);
int pthread_mutex_trylock(pthread_mutex_t *m);
int pthread_mutex_timedlock(pthread_mutex_t *restrict m,
    const struct timespec *restrict abstime);
int pthread_mutex_unlock(pthread_mutex_t *m);
int pthread_mutex_consistent(pthread_mutex_t *m);
int pthread_mutexattr_init(pthread_mutexattr_t *a);
int pthread_mutexattr_destroy(pthread_mutexattr_t *a);
int pthread_mutexattr_gettype(const pthread_mutexattr_t *restrict a,
    int *restrict type);
int pthread_mutexattr_settype(pthread_mutexattr_t *a, int type);
int pthread_mutexattr_getpshared(const pthread_mutexattr_t *restrict a,
    int *restrict v);
int pthread_mutexattr_setpshared(pthread_mutexattr_t *a, int v);
int pthread_mutexattr_getrobust(const pthread_mutexattr_t *restrict a,
    int *restrict v);
int pthread_mutexattr_setrobust(pthread_mutexattr_t *a, int v);
int pthread_mutexattr_getprotocol(const pthread_mutexattr_t *restrict a,
    int *restrict v);
int pthread_mutexattr_setprotocol(pthread_mutexattr_t *a, int v);

int pthread_cond_init(pthread_cond_t *restrict c,
    const pthread_condattr_t *restrict attr);
int pthread_cond_destroy(pthread_cond_t *c);
int pthread_cond_wait(pthread_cond_t *restrict c, pthread_mutex_t *restrict m);
int pthread_cond_timedwait(pthread_cond_t *restrict c,
    pthread_mutex_t *restrict m, const struct timespec *restrict abstime);
int pthread_cond_signal(pthread_cond_t *c);
int pthread_cond_broadcast(pthread_cond_t *c);
int pthread_condattr_init(pthread_condattr_t *a);
int pthread_condattr_destroy(pthread_condattr_t *a);
int pthread_condattr_getclock(const pthread_condattr_t *restrict a,
    clockid_t *restrict clk);
int pthread_condattr_setclock(pthread_condattr_t *a, clockid_t clk);
int pthread_condattr_getpshared(const pthread_condattr_t *restrict a,
    int *restrict v);
int pthread_condattr_setpshared(pthread_condattr_t *a, int v);

int pthread_rwlock_init(pthread_rwlock_t *restrict l,
    const pthread_rwlockattr_t *restrict attr);
int pthread_rwlock_destroy(pthread_rwlock_t *l);
int pthread_rwlock_rdlock(pthread_rwlock_t *l);
int pthread_rwlock_tryrdlock(pthread_rwlock_t *l);
int pthread_rwlock_timedrdlock(pthread_rwlock_t *restrict l,
    const struct timespec *restrict abstime);
int pthread_rwlock_wrlock(pthread_rwlock_t *l);
int pthread_rwlock_trywrlock(pthread_rwlock_t *l);
int pthread_rwlock_timedwrlock(pthread_rwlock_t *restrict l,
    const struct timespec *restrict abstime);
int pthread_rwlock_unlock(pthread_rwlock_t *l);
int pthread_rwlockattr_init(pthread_rwlockattr_t *a);
int pthread_rwlockattr_destroy(pthread_rwlockattr_t *a);
int pthread_rwlockattr_getpshared(const pthread_rwlockattr_t *restrict a,
    int *restrict v);
int pthread_rwlockattr_setpshared(pthread_rwlockattr_t *a, int v);

int pthread_spin_init(pthread_spinlock_t *s, int pshared);
int pthread_spin_destroy(pthread_spinlock_t *s);
int pthread_spin_lock(pthread_spinlock_t *s);
int pthread_spin_trylock(pthread_spinlock_t *s);
int pthread_spin_unlock(pthread_spinlock_t *s);

int pthread_barrier_init(pthread_barrier_t *restrict b,
    const pthread_barrierattr_t *restrict attr, unsigned count);
int pthread_barrier_destroy(pthread_barrier_t *b);
int pthread_barrier_wait(pthread_barrier_t *b);
int pthread_barrierattr_init(pthread_barrierattr_t *a);
int pthread_barrierattr_destroy(pthread_barrierattr_t *a);
int pthread_barrierattr_getpshared(const pthread_barrierattr_t *restrict a,
    int *restrict v);
int pthread_barrierattr_setpshared(pthread_barrierattr_t *a, int v);

int pthread_key_create(pthread_key_t *key, void (*destructor)(void *));
int pthread_key_delete(pthread_key_t key);
void *pthread_getspecific(pthread_key_t key);
int pthread_setspecific(pthread_key_t key, const void *value);

/* Cleanup handlers: a block-structured pair, as POSIX allows. */
struct __ptcleanup {
	void		(*__fn)(void *);
	void		*__arg;
	struct __ptcleanup *__next;
};
void __pthread_cleanup_push(struct __ptcleanup *c, void (*fn)(void *),
    void *arg);
void __pthread_cleanup_pop(struct __ptcleanup *c, int run);
#define pthread_cleanup_push(fn, arg) \
	do { struct __ptcleanup __cb; __pthread_cleanup_push(&__cb, fn, arg);
#define pthread_cleanup_pop(run) \
	__pthread_cleanup_pop(&__cb, (run)); } while (0)

__END_DECLS

#endif
