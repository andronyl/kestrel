/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * Kernel heap: a boundary-tag allocator over one physically contiguous
 * region carved out at boot.  Free blocks are kept on an unordered,
 * doubly-linked list and searched first-fit; adjacent free blocks are
 * coalesced immediately.
 *
 *   allocated block:  [ size|flags | magic ][ payload ............ ]
 *   free block:       [ size|flags | magic ][ next | prev ][ ... | size ]
 *
 * PREV_USED in a block's header says whether the block before it is in
 * use; if not, that block's size is in the word just before our header.
 */
#include <mm.h>

#define HDR_SIZE	8
#define ALIGN		8
#define MIN_BLOCK	24
#define F_USED		0x1
#define F_PREV_USED	0x2
#define F_MASK		0x7
#define MAGIC		0x6b686561u	/* "khea" */

struct block {
	uint32_t	size_flags;
	uint32_t	magic;
	/* Only valid while free: */
	struct block	*next;
	struct block	*prev;
};

static struct block *free_list;
static uintptr_t heap_start, heap_end;
static size_t heap_used;

static inline size_t bsize(const struct block *b)
{
	return b->size_flags & ~F_MASK;
}

static inline struct block *bnext(const struct block *b)
{
	return (struct block *)((uintptr_t)b + bsize(b));
}

static inline void set_footer(struct block *b)
{
	*(uint32_t *)((uintptr_t)b + bsize(b) - 4) = bsize(b);
}

static void list_insert(struct block *b)
{
	b->prev = NULL;
	b->next = free_list;
	if (free_list)
		free_list->prev = b;
	free_list = b;
}

static void list_remove(struct block *b)
{
	if (b->prev)
		b->prev->next = b->next;
	else
		free_list = b->next;
	if (b->next)
		b->next->prev = b->prev;
}

void kheap_init(size_t bytes)
{
	size_t npages = ALIGN_UP(bytes, PAGE_SIZE) / PAGE_SIZE;
	uintptr_t pa = pmm_alloc_contig(npages);

	if (!pa)
		panic("kheap: cannot reserve %zu KiB", bytes / 1024);
	heap_start = (uintptr_t)P2V(pa);
	heap_end = heap_start + npages * PAGE_SIZE;

	/* One big free block, then a zero-sized "used" epilogue. */
	struct block *b = (struct block *)heap_start;
	b->size_flags = (heap_end - heap_start - HDR_SIZE) | F_PREV_USED;
	b->magic = MAGIC;
	set_footer(b);
	list_insert(b);

	struct block *epilogue = bnext(b);
	epilogue->size_flags = F_USED;
	epilogue->magic = MAGIC;

	printk("kheap: %zu KiB at %p\n", npages * PAGE_SIZE / 1024,
	    (void *)heap_start);
}

static void check(const struct block *b)
{
	uintptr_t a = (uintptr_t)b;

	if (a < heap_start || a >= heap_end || b->magic != MAGIC)
		panic("kheap: corrupt block at %p", (void *)b);
}

/* Mark b used, splitting off the tail if it is large enough. */
static void take(struct block *b, size_t need)
{
	size_t size = bsize(b);
	uint32_t prev_flag = b->size_flags & F_PREV_USED;

	list_remove(b);
	if (size - need >= MIN_BLOCK) {
		struct block *rest = (struct block *)((uintptr_t)b + need);
		rest->size_flags = (size - need) | F_PREV_USED;
		rest->magic = MAGIC;
		set_footer(rest);
		list_insert(rest);
		size = need;
	} else {
		bnext(b)->size_flags |= F_PREV_USED;
	}
	b->size_flags = size | F_USED | prev_flag;
	heap_used += size;
}

static size_t request_size(size_t n)
{
	size_t need = ALIGN_UP(n + HDR_SIZE, ALIGN);
	return need < MIN_BLOCK ? MIN_BLOCK : need;
}

void *kmalloc(size_t n)
{
	if (n == 0 || n > heap_end - heap_start)
		return NULL;

	size_t need = request_size(n);
	for (struct block *b = free_list; b; b = b->next) {
		if (bsize(b) >= need) {
			take(b, need);
			return (char *)b + HDR_SIZE;
		}
	}
	return NULL;
}

void *kzalloc(size_t n)
{
	void *p = kmalloc(n);

	if (p)
		memset(p, 0, n);
	return p;
}

void kfree(void *p)
{
	if (!p)
		return;

	struct block *b = (struct block *)((char *)p - HDR_SIZE);
	check(b);
	if (!(b->size_flags & F_USED))
		panic("kheap: double free of %p", p);

	size_t size = bsize(b);
	uint32_t prev_flag = b->size_flags & F_PREV_USED;
	heap_used -= size;

	struct block *next = bnext(b);
	if (!(next->size_flags & F_USED)) {
		list_remove(next);
		size += bsize(next);
	}
	if (!prev_flag) {
		uint32_t prev_size = *(uint32_t *)((uintptr_t)b - 4);
		struct block *prev = (struct block *)((uintptr_t)b - prev_size);
		check(prev);
		list_remove(prev);
		size += prev_size;
		b = prev;
		prev_flag = b->size_flags & F_PREV_USED;
	}

	b->size_flags = size | prev_flag;
	set_footer(b);
	list_insert(b);
	bnext(b)->size_flags &= ~F_PREV_USED;
}

void *krealloc(void *p, size_t n)
{
	if (!p)
		return kmalloc(n);
	if (n == 0) {
		kfree(p);
		return NULL;
	}

	struct block *b = (struct block *)((char *)p - HDR_SIZE);
	check(b);
	size_t need = request_size(n);
	size_t have = bsize(b);
	if (have >= need)
		return p;

	/*
	 * Grow in place by absorbing a free successor.  b holds live data,
	 * so it must never pass through the free list (whose links would
	 * overwrite the start of the payload).
	 */
	struct block *next = bnext(b);
	if (!(next->size_flags & F_USED) && have + bsize(next) >= need) {
		size_t total = have + bsize(next);
		uint32_t prev_flag = b->size_flags & F_PREV_USED;

		list_remove(next);
		if (total - need >= MIN_BLOCK) {
			/* The block after rest already has PREV_USED clear. */
			struct block *rest = (struct block *)((uintptr_t)b + need);
			rest->size_flags = (total - need) | F_PREV_USED;
			rest->magic = MAGIC;
			set_footer(rest);
			list_insert(rest);
			total = need;
		} else {
			((struct block *)((uintptr_t)b + total))->size_flags |=
			    F_PREV_USED;
		}
		b->size_flags = total | F_USED | prev_flag;
		heap_used += total - have;
		return p;
	}

	void *q = kmalloc(n);
	if (!q)
		return NULL;
	memcpy(q, p, have - HDR_SIZE);
	kfree(p);
	return q;
}

void kheap_stats(size_t *total, size_t *used)
{
	*total = heap_end - heap_start;
	*used = heap_used;
}
