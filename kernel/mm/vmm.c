/* SPDX-License-Identifier: BSD-2-Clause */
#include <mm.h>
#include <x86.h>

#define PGDIR_ENTRIES	1024
#define KERNEL_PDE	PDX(KERNEL_BASE)
#define LARGE_PAGE	(1u << PGDIR_SHIFT)

static pde_t kpgdir[PGDIR_ENTRIES] __attribute__((aligned(PAGE_SIZE)));
pde_t *kernel_pgdir = kpgdir;

/*
 * Replace the boot page directory with one that maps all usable physical
 * memory at KERNEL_BASE and has nothing below it.
 */
void vmm_init(void)
{
	uintptr_t top = ALIGN_UP(pmm_phys_top(), LARGE_PAGE);

	if (top > PHYS_MAP_MAX || top == 0)
		top = PHYS_MAP_MAX;
	for (uintptr_t pa = 0; pa < top; pa += LARGE_PAGE)
		kpgdir[PDX(KERNEL_BASE + pa)] = pa | PTE_PS | PTE_W | PTE_P;
	write_cr3(V2P(kpgdir));
}

static uintptr_t alloc_zeroed(void)
{
	uintptr_t pa = pmm_alloc();

	if (pa)
		memset(P2V(pa), 0, PAGE_SIZE);
	return pa;
}

int as_create(struct addrspace *as)
{
	uintptr_t pa = alloc_zeroed();

	if (!pa)
		return -ENOMEM;
	as->pgdir = P2V(pa);
	memcpy(&as->pgdir[KERNEL_PDE], &kpgdir[KERNEL_PDE],
	    (PGDIR_ENTRIES - KERNEL_PDE) * sizeof(pde_t));
	as->heap_start = 0;
	as->brk = 0;
	as->stack_size = USTACK_MAX;
	return 0;
}

void as_destroy(struct addrspace *as)
{
	if (!as->pgdir)
		return;
	assert(read_cr3() != V2P(as->pgdir));

	for (unsigned i = 0; i < KERNEL_PDE; i++) {
		if (!(as->pgdir[i] & PTE_P))
			continue;
		pte_t *pt = P2V(PTE_ADDR(as->pgdir[i]));
		for (unsigned j = 0; j < 1024; j++)
			if (pt[j] & PTE_P)
				pmm_free(PTE_ADDR(pt[j]));
		pmm_free(PTE_ADDR(as->pgdir[i]));
	}
	pmm_free(V2P(as->pgdir));
	as->pgdir = NULL;
}

void as_activate(struct addrspace *as)
{
	write_cr3(V2P(as->pgdir));
}

static bool is_active(const struct addrspace *as)
{
	return read_cr3() == V2P(as->pgdir);
}

pte_t *as_walk(struct addrspace *as, uintptr_t va, bool create)
{
	pde_t *pde = &as->pgdir[PDX(va)];

	assert(va < USER_TOP);
	if (!(*pde & PTE_P)) {
		if (!create)
			return NULL;
		uintptr_t pa = alloc_zeroed();
		if (!pa)
			return NULL;
		/* Permissions are enforced at the PTE level. */
		*pde = pa | PTE_U | PTE_W | PTE_P;
	}
	pte_t *pt = P2V(PTE_ADDR(*pde));
	return &pt[PTX(va)];
}

int as_map_page(struct addrspace *as, uintptr_t va, uintptr_t pa,
    uint32_t flags)
{
	pte_t *pte = as_walk(as, va, true);

	if (!pte)
		return -ENOMEM;
	if (*pte & PTE_P)
		pmm_free(PTE_ADDR(*pte));
	*pte = pa | flags | PTE_P;
	if (is_active(as))
		invlpg(va);
	return 0;
}

int as_map_zero(struct addrspace *as, uintptr_t va, size_t len,
    uint32_t flags)
{
	uintptr_t end = ALIGN_UP(va + len, PAGE_SIZE);

	for (va = ALIGN_DOWN(va, PAGE_SIZE); va < end; va += PAGE_SIZE) {
		pte_t *pte = as_walk(as, va, true);
		if (!pte)
			return -ENOMEM;
		if (*pte & PTE_P) {
			/* Overlapping segments: widen permissions. */
			*pte |= flags & PTE_W;
			continue;
		}
		uintptr_t pa = alloc_zeroed();
		if (!pa)
			return -ENOMEM;
		*pte = pa | flags | PTE_P;
	}
	return 0;
}

/*
 * Duplicate an address space for fork().  Writable pages become read-only
 * and shared in both spaces, marked PTE_COW; the first write to either
 * copy faults and as_fault() gives the writer its own page.
 */
int as_clone(struct addrspace *dst, struct addrspace *src)
{
	int err = as_create(dst);

	if (err)
		return err;
	dst->heap_start = src->heap_start;
	dst->brk = src->brk;
	dst->stack_size = src->stack_size;

	for (unsigned i = 0; i < KERNEL_PDE; i++) {
		if (!(src->pgdir[i] & PTE_P))
			continue;
		pte_t *spt = P2V(PTE_ADDR(src->pgdir[i]));
		uintptr_t dpt_pa = alloc_zeroed();
		if (!dpt_pa) {
			as_destroy(dst);
			return -ENOMEM;
		}
		pte_t *dpt = P2V(dpt_pa);
		dst->pgdir[i] = dpt_pa | PTE_U | PTE_W | PTE_P;

		for (unsigned j = 0; j < 1024; j++) {
			if (!(spt[j] & PTE_P))
				continue;
			if (spt[j] & (PTE_W | PTE_COW))
				spt[j] = (spt[j] & ~PTE_W) | PTE_COW;
			dpt[j] = spt[j];
			pmm_ref(PTE_ADDR(spt[j]));
		}
	}

	if (is_active(src))
		write_cr3(read_cr3());
	return 0;
}

static bool in_demand_zero_region(struct addrspace *as, uintptr_t va)
{
	if (va >= as->heap_start && va < as->brk)
		return true;
	return va >= USTACK_TOP - as->stack_size && va < USTACK_TOP;
}

/*
 * Resolve a fault on a user address: break copy-on-write sharing, or
 * supply a zeroed page for the heap and stack.  Returns -EFAULT if the
 * access is genuinely invalid.
 */
int as_fault(struct addrspace *as, uintptr_t va, bool write)
{
	if (va < USER_BASE || va >= USER_TOP)
		return -EFAULT;

	va = ALIGN_DOWN(va, PAGE_SIZE);
	pte_t *pte = as_walk(as, va, false);

	if (pte && (*pte & PTE_P)) {
		if (!write || (*pte & PTE_W))
			return 0;
		if (!(*pte & PTE_COW))
			return -EFAULT;

		uintptr_t old = PTE_ADDR(*pte);
		uint32_t flags = (*pte & ~(PAGE_MASK | PTE_COW)) | PTE_W;
		if (pmm_refcount(old) == 1) {
			*pte = old | flags;
		} else {
			uintptr_t pa = pmm_alloc();
			if (!pa)
				return -ENOMEM;
			memcpy(P2V(pa), P2V(old), PAGE_SIZE);
			pmm_free(old);
			*pte = pa | flags;
		}
		if (is_active(as))
			invlpg(va);
		return 0;
	}

	if (!in_demand_zero_region(as, va))
		return -EFAULT;
	return as_map_zero(as, va, PAGE_SIZE, PTE_U | PTE_W);
}

int as_set_brk(struct addrspace *as, uintptr_t newbrk)
{
	if (newbrk < as->heap_start || newbrk >= USTACK_TOP - USTACK_MAX)
		return -ENOMEM;

	uintptr_t old_end = ALIGN_UP(as->brk, PAGE_SIZE);
	uintptr_t new_end = ALIGN_UP(newbrk, PAGE_SIZE);
	for (uintptr_t va = new_end; va < old_end; va += PAGE_SIZE) {
		pte_t *pte = as_walk(as, va, false);
		if (pte && (*pte & PTE_P)) {
			pmm_free(PTE_ADDR(*pte));
			*pte = 0;
			if (is_active(as))
				invlpg(va);
		}
	}
	as->brk = newbrk;
	return 0;
}
