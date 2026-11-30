/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _MM_H
#define _MM_H

#include <kernel.h>

struct multiboot_info;
struct proc;

/*
 * Virtual memory layout
 *
 *   0x00000000 - 0x00000fff   unmapped (catches NULL dereferences)
 *   0x08048000 - ...          program image (ELF PT_LOAD segments)
 *   ...        - brk          heap, demand-zero
 *   USTACK_TOP - USTACK_MAX   user stack, demand-zero, grows down
 *   0xc0000000 - ...          kernel: all of physical memory, linearly
 *
 * The kernel half is built once at boot from 4 MiB pages and shared by
 * every address space, so kernel mappings never need to be synchronised.
 */
#define KERNEL_BASE	0xC0000000u
#define PHYS_MAP_MAX	0x38000000u	/* 896 MiB of RAM directly mapped */

#define USER_BASE	0x00001000u
#define USER_TOP	KERNEL_BASE
#define USTACK_TOP	0xBFFF0000u
#define USTACK_MAX	(8u << 20)

#define PAGE_SIZE	4096u
#define PAGE_SHIFT	12
#define PGDIR_SHIFT	22
#define PAGE_MASK	(~(PAGE_SIZE - 1))

#define PTE_P		0x001	/* present */
#define PTE_W		0x002	/* writable */
#define PTE_U		0x004	/* user accessible */
#define PTE_PS		0x080	/* 4 MiB page (PDE only) */
#define PTE_COW		0x200	/* software: shared copy-on-write */

#define PDX(va)		(((uintptr_t)(va) >> PGDIR_SHIFT) & 0x3ff)
#define PTX(va)		(((uintptr_t)(va) >> PAGE_SHIFT) & 0x3ff)
#define PTE_ADDR(pte)	((pte) & PAGE_MASK)

typedef uint32_t pte_t;
typedef uint32_t pde_t;

#define P2V(pa)		((void *)((uintptr_t)(pa) + KERNEL_BASE))
#define V2P(va)		((uintptr_t)(va) - KERNEL_BASE)

/* pmm.c: physical page frames */
void pmm_init(struct multiboot_info *mbi);
uintptr_t pmm_alloc(void);
uintptr_t pmm_alloc_contig(size_t npages);
void pmm_ref(uintptr_t pa);
void pmm_free(uintptr_t pa);
unsigned pmm_refcount(uintptr_t pa);
size_t pmm_free_pages(void);
size_t pmm_total_pages(void);
void pmm_reserve(uintptr_t start, uintptr_t end);
void pmm_release(uintptr_t start, uintptr_t end);
uintptr_t pmm_phys_top(void);

/* kheap.c */
void kheap_init(size_t bytes);
void *kmalloc(size_t size);
void *kzalloc(size_t size);
void *krealloc(void *p, size_t size);
void kfree(void *p);
void kheap_stats(size_t *total, size_t *used);

/* vmm.c: address spaces */
struct addrspace {
	pde_t		*pgdir;
	uintptr_t	heap_start;
	uintptr_t	brk;
	size_t		stack_size;	/* RLIMIT_STACK, at most USTACK_MAX */
};

extern pde_t *kernel_pgdir;

void vmm_init(void);
int as_create(struct addrspace *as);
void as_destroy(struct addrspace *as);
int as_clone(struct addrspace *dst, struct addrspace *src);
void as_activate(struct addrspace *as);
int as_map_page(struct addrspace *as, uintptr_t va, uintptr_t pa, uint32_t flags);
int as_map_zero(struct addrspace *as, uintptr_t va, size_t len, uint32_t flags);
pte_t *as_walk(struct addrspace *as, uintptr_t va, bool create);
int as_fault(struct addrspace *as, uintptr_t va, bool write);
int as_set_brk(struct addrspace *as, uintptr_t newbrk);

/* uaccess.c */
int uaccess_ok(const void *uptr, size_t len, bool write);
int copy_from_user(void *dst, const void *usrc, size_t n);
int copy_to_user(void *udst, const void *src, size_t n);
long strncpy_from_user(char *dst, const char *usrc, size_t max);
long strnlen_user(const char *usrc, size_t max);
char *user_strdup(const char *usrc, size_t max);

#endif
