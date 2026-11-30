/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * malloc() over sbrk().
 *
 * Blocks carry a header with their size and an in-use bit, plus a footer
 * while free, so that free() can coalesce with both neighbours in O(1).
 * Free blocks sit on one doubly-linked list searched first-fit.  When the
 * free block at the top of the heap is large enough, the heap shrinks.
 *
 * Payloads are 16-byte aligned.  One lock serialises all threads.
 */
#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "pthread_impl.h"

#define ALIGN		16
#define HDR		16	/* header size; keeps payloads aligned */
#define MIN_BLOCK	32
#define USED		0x1
#define PREV_USED	0x2
#define FLAGS		0xf
#define GROW_MIN	(64 * 1024)
#define TRIM_THRESHOLD	(256 * 1024)

struct block {
	size_t		size_flags;
	size_t		pad[3];
	/* Only while free: */
	struct block	*next;
	struct block	*prev;
};

static struct block *free_list;
static char *heap_lo, *heap_hi;		/* [lo, hi) is ours; hi = epilogue */

static inline size_t bsize(const struct block *b)
{
	return b->size_flags & ~(size_t)FLAGS;
}

static inline struct block *bnext(const struct block *b)
{
	return (struct block *)((char *)b + bsize(b));
}

static inline void set_footer(struct block *b)
{
	((size_t *)bnext(b))[-1] = bsize(b);
}

static void list_add(struct block *b)
{
	b->prev = NULL;
	b->next = free_list;
	if (free_list)
		free_list->prev = b;
	free_list = b;
}

static void list_del(struct block *b)
{
	if (b->prev)
		b->prev->next = b->next;
	else
		free_list = b->next;
	if (b->next)
		b->next->prev = b->prev;
}

/* Write a zero-sized in-use block at hi so bnext() always stops there. */
static void set_epilogue(size_t prev_used)
{
	struct block *e = (struct block *)heap_hi;

	e->size_flags = USED | prev_used;
}

/*
 * Merge free block b, which must not be on the free list yet, with any
 * free neighbours.  Returns the merged block, also not on the list.
 */
static struct block *coalesce(struct block *b)
{
	struct block *next = bnext(b);

	if (!(next->size_flags & USED)) {
		list_del(next);
		b->size_flags += bsize(next);
	}
	if (!(b->size_flags & PREV_USED)) {
		size_t psize = ((size_t *)b)[-1];
		struct block *prev = (struct block *)((char *)b - psize);
		list_del(prev);
		prev->size_flags += bsize(b);
		b = prev;
	}
	set_footer(b);
	bnext(b)->size_flags &= ~(size_t)PREV_USED;
	return b;
}

static struct block *grow(size_t need)
{
	size_t amount = need < GROW_MIN ? GROW_MIN : need;
	char *p;

	if (!heap_lo) {
		/* Align the start of the heap and leave room for the epilogue. */
		char *cur = sbrk(0);
		size_t pad = (ALIGN - (uintptr_t)cur % ALIGN) % ALIGN;
		if (sbrk(pad + HDR) == (void *)-1)
			return NULL;
		heap_lo = heap_hi = cur + pad;
		set_epilogue(PREV_USED);
	}

	p = sbrk(amount);
	if (p == (void *)-1)
		return NULL;

	/* The old epilogue becomes the header of the new free block. */
	struct block *b = (struct block *)heap_hi;
	size_t prev_used = b->size_flags & PREV_USED;
	b->size_flags = amount | prev_used;
	heap_hi += amount;
	set_epilogue(0);
	b = coalesce(b);
	list_add(b);
	return b;
}

static size_t request(size_t n)
{
	if (n > SIZE_MAX / 2)
		return 0;
	size_t need = (n + HDR + ALIGN - 1) & ~(size_t)(ALIGN - 1);
	return need < MIN_BLOCK ? MIN_BLOCK : need;
}

static void *take(struct block *b, size_t need)
{
	size_t size = bsize(b);
	size_t prev_used = b->size_flags & PREV_USED;

	list_del(b);
	if (size - need >= MIN_BLOCK) {
		struct block *rest = (struct block *)((char *)b + need);
		rest->size_flags = (size - need) | PREV_USED;
		set_footer(rest);
		list_add(rest);
		size = need;
	} else {
		bnext(b)->size_flags |= PREV_USED;
	}
	b->size_flags = size | USED | prev_used;
	return (char *)b + HDR;
}

volatile int __malloc_lock;

static void *malloc_locked(size_t n)
{
	size_t need = request(n);
	struct block *b;

	if (!need) {
		errno = ENOMEM;
		return NULL;
	}
	for (b = free_list; b; b = b->next)
		if (bsize(b) >= need)
			return take(b, need);
	b = grow(need);
	if (!b) {
		errno = ENOMEM;
		return NULL;
	}
	if (bsize(b) < need)
		b = grow(need);	/* grow() may coalesce with a smaller tail */
	if (!b || bsize(b) < need) {
		errno = ENOMEM;
		return NULL;
	}
	return take(b, need);
}

static void trim(struct block *b)
{
	if (bnext(b) != (struct block *)heap_hi || bsize(b) < TRIM_THRESHOLD)
		return;
	size_t keep = GROW_MIN;
	size_t release = bsize(b) - keep;
	if (sbrk(-(intptr_t)release) == (void *)-1)
		return;
	heap_hi -= release;
	b->size_flags -= release;
	set_footer(b);
	set_epilogue(0);
}

static void free_locked(void *p)
{
	if (!p)
		return;
	struct block *b = (struct block *)((char *)p - HDR);
	b->size_flags &= ~(size_t)USED;
	b = coalesce(b);
	list_add(b);
	trim(b);
}

/* Alignments beyond 16: carve a free block off the front. */
static void *memalign_locked(size_t align, size_t n)
{
	if (align <= ALIGN)
		return malloc_locked(n);
	size_t need = request(n);
	if (!need || need > SIZE_MAX - align - 2 * MIN_BLOCK)
		return NULL;
	char *p = malloc_locked(need + align + MIN_BLOCK);
	if (!p)
		return NULL;

	struct block *b = (struct block *)(p - HDR);
	uintptr_t q = ((uintptr_t)p + MIN_BLOCK + align - 1) & ~(align - 1);
	struct block *nb = (struct block *)(q - HDR);
	size_t lead = (char *)nb - (char *)b;
	size_t total = bsize(b);

	b->size_flags = lead | (b->size_flags & PREV_USED);
	nb->size_flags = (total - lead) | USED;
	set_footer(b);
	list_add(coalesce(b));
	return (void *)q;
}

void *malloc(size_t n)
{
	__lock(&__malloc_lock);
	void *p = malloc_locked(n);
	__unlock(&__malloc_lock);
	return p;
}

void free(void *p)
{
	if (!p)
		return;
	__lock(&__malloc_lock);
	free_locked(p);
	__unlock(&__malloc_lock);
}

int posix_memalign(void **out, size_t align, size_t n)
{
	if (align < sizeof(void *) || (align & (align - 1)))
		return EINVAL;
	__lock(&__malloc_lock);
	void *p = memalign_locked(align, n);
	__unlock(&__malloc_lock);
	if (!p)
		return ENOMEM;
	*out = p;
	return 0;
}

void *aligned_alloc(size_t align, size_t n)
{
	void *p;
	int err = posix_memalign(&p, align, n);

	if (err) {
		errno = err;
		return NULL;
	}
	return p;
}

void *memalign(size_t align, size_t n)
{
	return aligned_alloc(align, n);
}

size_t malloc_usable_size(void *p)
{
	return p ? bsize((struct block *)((char *)p - HDR)) - HDR : 0;
}

void *calloc(size_t n, size_t size)
{
	if (size && n > SIZE_MAX / size) {
		errno = ENOMEM;
		return NULL;
	}
	void *p = malloc(n * size);
	if (p)
		memset(p, 0, n * size);
	return p;
}

static void *realloc_locked(void *p, size_t n)
{
	if (!p)
		return malloc_locked(n);
	if (n == 0) {
		free_locked(p);
		return NULL;
	}

	struct block *b = (struct block *)((char *)p - HDR);
	size_t need = request(n);
	size_t have = bsize(b);
	if (!need) {
		errno = ENOMEM;
		return NULL;
	}
	if (have >= need)
		return p;

	struct block *next = bnext(b);
	if (!(next->size_flags & USED) && have + bsize(next) >= need) {
		list_del(next);
		b->size_flags += bsize(next);
		bnext(b)->size_flags |= PREV_USED;
		/* Split off any excess through the normal path. */
		size_t total = bsize(b);
		if (total - need >= MIN_BLOCK) {
			struct block *rest = (struct block *)((char *)b + need);
			rest->size_flags = (total - need) | PREV_USED;
			b->size_flags = need | (b->size_flags & FLAGS);
			set_footer(rest);
			list_add(rest);
			bnext(rest)->size_flags &= ~(size_t)PREV_USED;
		}
		return p;
	}

	void *q = malloc_locked(n);
	if (!q)
		return NULL;
	memcpy(q, p, have - HDR);
	free_locked(p);
	return q;
}

void *realloc(void *p, size_t n)
{
	__lock(&__malloc_lock);
	void *q = realloc_locked(p, n);
	__unlock(&__malloc_lock);
	return q;
}

void *reallocarray(void *p, size_t n, size_t size)
{
	if (size && n > SIZE_MAX / size) {
		errno = ENOMEM;
		return NULL;
	}
	return realloc(p, n * size);
}
