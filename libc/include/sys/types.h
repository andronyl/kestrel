/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _SYS_TYPES_H
#define _SYS_TYPES_H

#include <bits/cdefs.h>
__BEGIN_DECLS

#include <stddef.h>
#include <abi/types.h>

typedef __k_pid_t	pid_t;
typedef __k_uid_t	uid_t;
typedef __k_gid_t	gid_t;
typedef __k_mode_t	mode_t;
typedef __k_dev_t	dev_t;
typedef __k_ino_t	ino_t;
typedef __k_nlink_t	nlink_t;
typedef __k_off_t	off_t;
typedef __k_time_t	time_t;
typedef __k_blksize_t	blksize_t;
typedef __k_blkcnt_t	blkcnt_t;
typedef __k_clockid_t	clockid_t;
typedef long		ssize_t;
typedef unsigned	useconds_t;
typedef long		suseconds_t;
typedef long		clock_t;
typedef unsigned	id_t;

typedef char		*caddr_t;	/* BSD: a core address */
typedef unsigned char	u_char;
typedef unsigned short	u_short;
typedef unsigned int	u_int;
typedef unsigned long	u_long;
/* System V */
typedef unsigned short	ushort;
typedef unsigned int	uint;
typedef unsigned long	ulong;

/* Threads: <pthread.h> has the details. */
typedef struct __pthread *pthread_t;
typedef unsigned pthread_key_t;
typedef int key_t;
typedef int pthread_once_t;
typedef volatile int pthread_spinlock_t;

typedef struct {
	volatile int	__lock;
	int		__type;
	int		__owner;
	int		__count;
} pthread_mutex_t;

typedef struct {
	volatile int	__seq;
	int		__clock;
} pthread_cond_t;

typedef struct {
	pthread_mutex_t	__m;
	pthread_cond_t	__c;
	int		__readers;
	int		__writer;
	int		__waiting;
} pthread_rwlock_t;

typedef struct {
	pthread_mutex_t	__m;
	pthread_cond_t	__c;
	unsigned	__count;
	unsigned	__waiting;
	unsigned	__cycle;
} pthread_barrier_t;

typedef struct {
	size_t		__stacksize;
	void		*__stackaddr;
	size_t		__guardsize;
	int		__detach;
	int		__inherit;
	int		__policy;
	int		__priority;
} pthread_attr_t;

typedef struct { int __type, __pshared, __robust, __protocol; } pthread_mutexattr_t;
typedef struct { int __clock, __pshared; } pthread_condattr_t;
typedef struct { int __pshared; } pthread_rwlockattr_t;
typedef struct { int __pshared; } pthread_barrierattr_t;

__END_DECLS

#endif
