/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _KERNEL_H
#define _KERNEL_H

#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <abi/errno.h>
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
typedef __k_sigset_t	sigset_t;
typedef int32_t		ssize_t;

#define KERNEL_NAME	"Kestrel"
#define KERNEL_RELEASE	"0.1.0"

#define ARRAY_SIZE(a)	(sizeof(a) / sizeof((a)[0]))
#define SSIZE_MAX	0x7fffffff

#define MIN(a, b)	((a) < (b) ? (a) : (b))
#define MAX(a, b)	((a) > (b) ? (a) : (b))
#define ALIGN_UP(x, a)	(((x) + ((a) - 1)) & ~((a) - 1))
#define ALIGN_DOWN(x, a) ((x) & ~((a) - 1))

#define container_of(ptr, type, member) \
	((type *)((char *)(ptr) - offsetof(type, member)))

#define __packed	__attribute__((packed))
#define __noreturn	__attribute__((noreturn))
#define __printf(a, b)	__attribute__((format(printf, a, b)))
#define likely(x)	__builtin_expect(!!(x), 1)
#define unlikely(x)	__builtin_expect(!!(x), 0)

/* main.c */
__attribute__((noreturn)) void kmain(uint32_t magic, uint32_t mbi_phys);

/* lib/printk.c */
void printk(const char *fmt, ...) __printf(1, 2);
void vprintk(const char *fmt, va_list ap);
int snprintf(char *buf, size_t size, const char *fmt, ...) __printf(3, 4);
void random_bytes(void *buf, size_t n);	/* fs/devfs.c; not cryptographic */
int vsnprintf(char *buf, size_t size, const char *fmt, va_list ap);
void panic(const char *fmt, ...) __printf(1, 2) __noreturn;

#define assert(cond)							\
	do {								\
		if (unlikely(!(cond)))					\
			panic("assertion failed: %s (%s:%d)",		\
			    #cond, __FILE__, __LINE__);			\
	} while (0)

/* lib/string.c */
void *memcpy(void *dst, const void *src, size_t n);
void *memmove(void *dst, const void *src, size_t n);
void *memset(void *dst, int c, size_t n);
int memcmp(const void *a, const void *b, size_t n);
size_t strlen(const char *s);
size_t strnlen(const char *s, size_t max);
int strcmp(const char *a, const char *b);
int strncmp(const char *a, const char *b, size_t n);
int strcasecmp(const char *a, const char *b);
char *strchr(const char *s, int c);
size_t strlcpy(char *dst, const char *src, size_t size);

/*
 * Returned by an interrupted blocking operation that may be transparently
 * restarted.  Signal delivery turns it into EINTR or a restart; it never
 * reaches user space.
 */
#define ERESTARTSYS	512
/* Like ERESTARTSYS, but EINTR whenever a handler runs, SA_RESTART or not. */
#define ERESTARTNOHAND	514

/* Error pointers, for functions that return either an object or -errno. */
#define MAX_ERRNO	4095
static inline void *ERR_PTR(long err) { return (void *)err; }
static inline long PTR_ERR(const void *p) { return (long)p; }
static inline bool IS_ERR(const void *p)
{
	return (unsigned long)p >= (unsigned long)-MAX_ERRNO;
}

#endif
