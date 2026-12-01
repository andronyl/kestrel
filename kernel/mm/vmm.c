/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * Address spaces: page tables, the areas that mmap() creates, and page
 * fault resolution.
 *
 * Every user page is either private or shared.  A private page belongs to
 * one address space; fork() shares it copy-on-write (PTE_COW).  A shared
 * page (PTE_SHARED) comes from a MAP_SHARED mapping of a file or device
 * and is never copied.  File pages are the file's own frames, so a
 * MAP_SHARED write is a write to the file.
 */
#include <mm.h>
#include <vfs.h>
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

/*
 * Device registers live above the directly mapped RAM, in 4 MiB uncached
 * pages from MMIO_BASE up.  Drivers map them while the kernel starts, so
 * every address space, made later from kpgdir, has them.
 */
void *ioremap(uintptr_t pa, size_t len)
{
	static uintptr_t next = MMIO_BASE;
	uintptr_t base = pa & ~(LARGE_PAGE - 1);
	uintptr_t end = ALIGN_UP(pa + len, LARGE_PAGE);

	/* Already mapped (two devices in one 4 MiB region)? */
	for (uintptr_t va = MMIO_BASE; va < next; va += LARGE_PAGE) {
		if ((kpgdir[PDX(va)] & ~(LARGE_PAGE - 1)) == base &&
		    end - base <= LARGE_PAGE)
			return (void *)(va + (pa - base));
	}
	if (next + (end - base) > 0xFFC00000u || next + (end - base) < next) {
		printk("ioremap: no room for %08x\n", (unsigned)pa);
		return NULL;
	}
	uintptr_t va = next;
	for (uintptr_t p = base; p < end; p += LARGE_PAGE, next += LARGE_PAGE)
		kpgdir[PDX(next)] = p | PTE_PS | PTE_PCD | PTE_PWT | PTE_W |
		    PTE_P;
	write_cr3(V2P(kpgdir));
	return (void *)(va + (pa - base));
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
	as->areas = NULL;
	as->heap_start = 0;
	as->brk = 0;
	as->stack_size = USTACK_MAX;
	return 0;
}

static void free_frame(pte_t pte)
{
	if (!(pte & PTE_NOREF))
		pmm_free(PTE_ADDR(pte));
}

static void area_free(struct vm_area *a)
{
	if (a->ino)
		iput(a->ino);
	kfree(a);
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
				free_frame(pt[j]);
		pmm_free(PTE_ADDR(as->pgdir[i]));
	}
	pmm_free(V2P(as->pgdir));
	as->pgdir = NULL;
	while (as->areas) {
		struct vm_area *a = as->areas;
		as->areas = a->next;
		area_free(a);
	}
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
		free_frame(*pte);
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

	struct vm_area **tail = &dst->areas;
	for (struct vm_area *a = src->areas; a; a = a->next) {
		struct vm_area *c = kmalloc(sizeof(*c));
		if (!c) {
			as_destroy(dst);
			return -ENOMEM;
		}
		*c = *a;
		c->next = NULL;
		if (c->ino)
			iget(c->ino);
		*tail = c;
		tail = &c->next;
	}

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
			if (!(spt[j] & PTE_SHARED) && (spt[j] & (PTE_W | PTE_COW)))
				spt[j] = (spt[j] & ~PTE_W) | PTE_COW;
			dpt[j] = spt[j];
			if (!(spt[j] & PTE_NOREF))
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

struct vm_area *as_find_area(struct addrspace *as, uintptr_t va)
{
	for (struct vm_area *a = as->areas; a && a->start <= va; a = a->next)
		if (va < a->end)
			return a;
	return NULL;
}

/* The PTE bits for a page of an area, before copy-on-write is considered. */
static uint32_t area_pte_flags(const struct vm_area *a)
{
	uint32_t f = 0;

	if (a->flags & VM_PROT)
		f |= PTE_U;
	if (a->flags & VM_SHARED) {
		f |= PTE_SHARED;
		if (a->flags & VM_WRITE)
			f |= PTE_W;
	}
	if (a->flags & VM_IO)
		f |= PTE_NOREF;
	return f;
}

static int set_pte(struct addrspace *as, uintptr_t va, pte_t val)
{
	pte_t *pte = as_walk(as, va, true);

	if (!pte)
		return -ENOMEM;
	*pte = val;
	if (is_active(as))
		invlpg(va);
	return 0;
}

/* Fill a page of an area for the first time. */
static int fault_in(struct addrspace *as, struct vm_area *a, uintptr_t va,
    bool write)
{
	uint32_t flags = area_pte_flags(a);
	uintptr_t pa;
	int err;

	if (a->flags & VM_IO)
		return set_pte(as, va, (a->phys + (va - a->start)) | flags | PTE_P);

	if (!a->ino) {
		/* Anonymous private memory: a zeroed page of our own. */
		if (!(pa = alloc_zeroed()))
			return -ENOMEM;
		if (a->flags & VM_WRITE)
			flags |= PTE_W;
		err = set_pte(as, va, pa | flags | PTE_P);
		if (err)
			pmm_free(pa);
		return err;
	}

	if (!a->ino->iops->getpage)
		return -EFAULT;
	err = a->ino->iops->getpage(a->ino,
	    a->pgoff + (va - a->start) / PAGE_SIZE, &pa);
	if (err)
		return -EFAULT;

	if (!(a->flags & VM_SHARED) && write) {
		/* A private write gets its own copy straight away. */
		uintptr_t copy = pmm_alloc();
		if (!copy)
			return -ENOMEM;
		memcpy(P2V(copy), P2V(pa), PAGE_SIZE);
		err = set_pte(as, va, copy | flags | PTE_W | PTE_P);
		if (err)
			pmm_free(copy);
		return err;
	}
	if (!(a->flags & VM_SHARED) && (a->flags & VM_WRITE))
		flags |= PTE_COW;
	pmm_ref(pa);
	err = set_pte(as, va, pa | flags | PTE_P);
	if (err)
		pmm_free(pa);
	return err;
}

/*
 * Resolve a fault on a user address: break copy-on-write sharing, supply
 * a zeroed page for the heap and stack, or bring in a page of a mapped
 * area.  Returns -EFAULT if the access is genuinely invalid.
 */
int as_fault(struct addrspace *as, uintptr_t va, bool write)
{
	struct vm_area *a;

	if (va < USER_BASE || va >= USER_TOP)
		return -EFAULT;

	va = ALIGN_DOWN(va, PAGE_SIZE);
	a = as_find_area(as, va);
	if (a) {
		if (!(a->flags & VM_PROT) || (write && !(a->flags & VM_WRITE)))
			return -EFAULT;
	} else if (!in_demand_zero_region(as, va)) {
		return -EFAULT;
	}

	pte_t *pte = as_walk(as, va, false);
	if (!pte || !(*pte & PTE_P)) {
		if (a)
			return fault_in(as, a, va, write);
		return as_map_zero(as, va, PAGE_SIZE, PTE_U | PTE_W);
	}

	if (!(*pte & PTE_U))
		return -EFAULT;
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

/* Remove the pages in [start, end) from the page tables. */
static void unmap_pages(struct addrspace *as, uintptr_t start, uintptr_t end)
{
	for (uintptr_t va = start; va < end; va += PAGE_SIZE) {
		if (!(as->pgdir[PDX(va)] & PTE_P)) {
			va = ALIGN_DOWN(va, 1u << PGDIR_SHIFT) +
			    (1u << PGDIR_SHIFT) - PAGE_SIZE;
			continue;
		}
		pte_t *pte = as_walk(as, va, false);
		if (*pte & PTE_P) {
			free_frame(*pte);
			*pte = 0;
			if (is_active(as))
				invlpg(va);
		}
	}
}

int as_set_brk(struct addrspace *as, uintptr_t newbrk)
{
	if (newbrk < as->heap_start || newbrk >= USTACK_TOP - USTACK_MAX)
		return -ENOMEM;

	uintptr_t old_end = ALIGN_UP(as->brk, PAGE_SIZE);
	uintptr_t new_end = ALIGN_UP(newbrk, PAGE_SIZE);
	if (new_end > old_end)
		for (struct vm_area *a = as->areas; a; a = a->next)
			if (a->start < new_end && a->end > old_end)
				return -ENOMEM;
	unmap_pages(as, new_end, old_end);
	as->brk = newbrk;
	return 0;
}

/* Split a so that addr starts an area of its own; addr is inside a. */
static int split(struct vm_area *a, uintptr_t addr)
{
	struct vm_area *b;

	if (addr <= a->start || addr >= a->end)
		return 0;
	if (!(b = kmalloc(sizeof(*b))))
		return -ENOMEM;
	*b = *a;
	b->start = addr;
	if (a->flags & VM_IO)
		b->phys = a->phys + (addr - a->start);
	else
		b->pgoff = a->pgoff + (addr - a->start) / PAGE_SIZE;
	if (b->ino)
		iget(b->ino);
	a->end = addr;
	a->next = b;
	return 0;
}

/* Split the areas so that start and end fall on area boundaries. */
static int split_range(struct addrspace *as, uintptr_t start, uintptr_t end)
{
	struct vm_area *a = as_find_area(as, start);
	int err = a ? split(a, start) : 0;

	if (!err && (a = as_find_area(as, end - 1)))
		err = split(a, end);
	return err;
}

int as_unmap(struct addrspace *as, uintptr_t start, size_t len)
{
	uintptr_t end = start + ALIGN_UP(len, PAGE_SIZE);
	struct vm_area **link;
	int err;

	if ((start & (PAGE_SIZE - 1)) || len == 0 || end < start ||
	    start < USER_BASE || end > USER_TOP)
		return -EINVAL;
	if ((err = split_range(as, start, end)) != 0)
		return err;
	for (link = &as->areas; *link;) {
		struct vm_area *a = *link;
		if (a->start >= start && a->end <= end) {
			unmap_pages(as, a->start, a->end);
			*link = a->next;
			area_free(a);
		} else {
			link = &a->next;
		}
	}
	return 0;
}

static bool range_free(struct addrspace *as, uintptr_t start, uintptr_t end)
{
	if (start < ALIGN_UP(as->brk, PAGE_SIZE) || end > MMAP_TOP ||
	    start < USER_BASE)
		return false;
	for (struct vm_area *a = as->areas; a; a = a->next)
		if (a->start < end && a->end > start)
			return false;
	return true;
}

/* The highest gap of len bytes below MMAP_TOP, above the heap. */
uintptr_t as_find_gap(struct addrspace *as, size_t len)
{
	uintptr_t floor = ALIGN_UP(as->brk, PAGE_SIZE);
	uintptr_t top = MMAP_TOP;

	if (len > top - floor)
		return 0;
	for (;;) {
		uintptr_t start = top - len;
		struct vm_area *clash = NULL;
		for (struct vm_area *a = as->areas; a; a = a->next)
			if (a->start < top && a->end > start)
				clash = a;	/* the highest overlapping area */
		if (!clash)
			return start;
		if (clash->start - floor < len)
			return 0;
		top = clash->start;
	}
}

/*
 * Create an area of len bytes.  With fixed, *addr is where it goes and
 * whatever was there is unmapped; otherwise *addr is a hint, and the
 * address chosen is returned through it.
 */
int as_map_area(struct addrspace *as, uintptr_t *addr, size_t len,
    unsigned flags, bool fixed, struct inode *ino, uint32_t pgoff,
    uintptr_t phys)
{
	uintptr_t start = *addr;
	struct vm_area *a, **link;
	int err;

	len = ALIGN_UP(len, PAGE_SIZE);
	if (len == 0)
		return -EINVAL;
	if (fixed) {
		if ((start & (PAGE_SIZE - 1)) || start < USER_BASE ||
		    start + len < start || start + len > USTACK_TOP - USTACK_MAX)
			return -EINVAL;
		if ((err = as_unmap(as, start, len)) != 0)
			return err;
	} else if (!start || (start & (PAGE_SIZE - 1)) ||
	    !range_free(as, start, start + len)) {
		if (!(start = as_find_gap(as, len)))
			return -ENOMEM;
	}

	if (!(a = kzalloc(sizeof(*a))))
		return -ENOMEM;
	a->start = start;
	a->end = start + len;
	a->flags = flags;
	a->ino = ino ? iget(ino) : NULL;
	a->pgoff = pgoff;
	a->phys = phys;
	for (link = &as->areas; *link && (*link)->start < start;
	    link = &(*link)->next)
		;
	a->next = *link;
	*link = a;
	*addr = start;
	return 0;
}

/* Make the PTE of a present page agree with its area's protection. */
static pte_t reprotect(pte_t pte, const struct vm_area *a)
{
	pte &= ~(PTE_U | PTE_W | PTE_COW);
	if (!(a->flags & VM_PROT))
		return pte;		/* PROT_NONE: kernel access only */
	pte |= PTE_U;
	if (!(a->flags & VM_WRITE))
		return pte;
	/*
	 * A private page may be shared with another address space, so it
	 * becomes writable through a copy-on-write fault, which takes the
	 * page over if it turns out to be ours alone.
	 */
	return pte | ((a->flags & VM_SHARED) ? PTE_W : PTE_COW);
}

int as_protect(struct addrspace *as, uintptr_t start, size_t len,
    unsigned prot)
{
	uintptr_t end = start + ALIGN_UP(len, PAGE_SIZE);
	uintptr_t va;
	int err;

	if (start & (PAGE_SIZE - 1) || end < start)
		return -EINVAL;
	/* The whole range must be mapped. */
	for (va = start; va < end;) {
		struct vm_area *a = as_find_area(as, va);
		if (!a)
			return -ENOMEM;
		if ((prot & VM_WRITE) && !(a->flags & VM_MAYWRITE))
			return -EACCES;
		va = a->end;
	}
	if ((err = split_range(as, start, end)) != 0)
		return err;
	for (struct vm_area *a = as->areas; a && a->start < end; a = a->next) {
		if (a->end <= start)
			continue;
		a->flags = (a->flags & ~VM_PROT) | (prot & VM_PROT);
		for (va = a->start; va < a->end; va += PAGE_SIZE) {
			if (!(as->pgdir[PDX(va)] & PTE_P))
				continue;
			pte_t *pte = as_walk(as, va, false);
			if (*pte & PTE_P) {
				*pte = reprotect(*pte, a);
				if (is_active(as))
					invlpg(va);
			}
		}
	}
	return 0;
}

/* Address spaces shared by threads are reference counted. */
struct addrspace *as_alloc(void)
{
	struct addrspace *as = kzalloc(sizeof(*as));

	if (!as)
		return NULL;
	if (as_create(as)) {
		kfree(as);
		return NULL;
	}
	as->refs = 1;
	return as;
}

void as_put(struct addrspace *as)
{
	if (!as || --as->refs)
		return;
	as_destroy(as);
	kfree(as);
}
