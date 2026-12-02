/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * Physical page frame allocator.
 *
 * Every frame below PHYS_MAP_MAX has a 16-bit reference count.  Zero means
 * free; FRAME_RESERVED marks frames that are not RAM or that hold the
 * kernel image and boot data.  Reference counts above one arise when
 * fork() shares pages copy-on-write, and when a file page is mapped into
 * several address spaces.
 */
#include <mm.h>
#include <multiboot.h>
#include <proc.h>

#define MAX_FRAMES	(PHYS_MAP_MAX / PAGE_SIZE)
#define FRAME_RESERVED	0xffff

extern char _kernel_start[], _kernel_end[];

static uint16_t frame_ref[MAX_FRAMES];
static size_t nframes;		/* one past the highest usable frame */
static size_t total_frames;
static size_t free_frames;
static size_t search_hint;

static void mark_range(uintptr_t start, uintptr_t end, uint16_t ref)
{
	size_t first = ALIGN_DOWN(start, PAGE_SIZE) / PAGE_SIZE;
	size_t last = ALIGN_UP(end, PAGE_SIZE) / PAGE_SIZE;

	for (size_t i = first; i < last && i < MAX_FRAMES; i++) {
		if (frame_ref[i] == 0 && ref != 0)
			free_frames--;
		else if (frame_ref[i] != 0 && ref == 0)
			free_frames++;
		frame_ref[i] = ref;
	}
}

static void add_ram(uint64_t base, uint64_t len)
{
	uint64_t start = ALIGN_UP(base, PAGE_SIZE);
	uint64_t end = ALIGN_DOWN(base + len, PAGE_SIZE);

	if (end > PHYS_MAP_MAX)
		end = PHYS_MAP_MAX;
	for (uint64_t pa = start; pa < end; pa += PAGE_SIZE) {
		size_t i = pa / PAGE_SIZE;
		if (frame_ref[i] == FRAME_RESERVED) {
			frame_ref[i] = 0;
			free_frames++;
			total_frames++;
		}
		if (i + 1 > nframes)
			nframes = i + 1;
	}
}

void pmm_init(struct multiboot_info *mbi)
{
	memset(frame_ref, 0xff, sizeof(frame_ref));	/* all FRAME_RESERVED */

	if (mbi->flags & MB_INFO_MEM_MAP) {
		uintptr_t p = mbi->mmap_addr;
		uintptr_t end = p + mbi->mmap_length;

		while (p < end) {
			struct multiboot_mmap_entry *e = P2V(p);
			if (e->type == MULTIBOOT_MEMORY_AVAILABLE)
				add_ram(e->addr, e->len);
			p += e->size + sizeof(e->size);
		}
	} else if (mbi->flags & MB_INFO_MEMORY) {
		add_ram(0x100000, (uint64_t)mbi->mem_upper * 1024);
	} else {
		panic("boot loader provided no memory map");
	}

	/*
	 * The first megabyte holds the BIOS data area, the boot loader's
	 * structures and legacy device memory.  It is not worth the trouble
	 * of picking it apart.
	 */
	pmm_reserve(0, 0x100000);
	pmm_reserve(V2P(_kernel_start), V2P(_kernel_end));

	/*
	 * The modules, and the boot loader's description of them, which is
	 * read once drivers have started allocating memory.  QEMU puts it
	 * just past the modules, above the first megabyte.
	 */
	pmm_reserve(V2P(mbi), V2P(mbi) + sizeof(*mbi));
	if (mbi->flags & MB_INFO_MODS) {
		struct multiboot_module *mods = P2V(mbi->mods_addr);
		pmm_reserve(mbi->mods_addr,
		    mbi->mods_addr + mbi->mods_count * sizeof(*mods));
		for (uint32_t i = 0; i < mbi->mods_count; i++)
			pmm_reserve(mods[i].mod_start, mods[i].mod_end);
	}

	printk("pmm: %zu KiB usable, %zu KiB free\n",
	    total_frames * (PAGE_SIZE / 1024),
	    free_frames * (PAGE_SIZE / 1024));
}

void pmm_reserve(uintptr_t start, uintptr_t end)
{
	mark_range(start, end, FRAME_RESERVED);
}

/* Return boot-time reservations (such as the initrd) to the free pool. */
void pmm_release(uintptr_t start, uintptr_t end)
{
	mark_range(ALIGN_UP(start, PAGE_SIZE), ALIGN_DOWN(end, PAGE_SIZE), 0);
}

uintptr_t pmm_phys_top(void)
{
	return (uintptr_t)nframes * PAGE_SIZE;
}

uintptr_t pmm_alloc(void)
{
	for (size_t n = 0; n < nframes; n++) {
		size_t i = (search_hint + n) % nframes;
		if (frame_ref[i] == 0) {
			frame_ref[i] = 1;
			free_frames--;
			search_hint = i + 1;
			return (uintptr_t)i * PAGE_SIZE;
		}
	}
	return 0;
}

uintptr_t pmm_alloc_contig(size_t npages)
{
	size_t run = 0;

	for (size_t i = 0; i < nframes; i++) {
		run = frame_ref[i] == 0 ? run + 1 : 0;
		if (run == npages) {
			size_t first = i + 1 - npages;
			for (size_t j = first; j <= i; j++)
				frame_ref[j] = 1;
			free_frames -= npages;
			return (uintptr_t)first * PAGE_SIZE;
		}
	}
	return 0;
}

void pmm_ref(uintptr_t pa)
{
	size_t i = pa / PAGE_SIZE;

	assert(i < nframes && frame_ref[i] != 0 &&
	    frame_ref[i] < FRAME_RESERVED - 1);
	frame_ref[i]++;
}

void pmm_free(uintptr_t pa)
{
	size_t i = pa / PAGE_SIZE;

	assert(i < nframes);
	assert(frame_ref[i] != 0 && frame_ref[i] != FRAME_RESERVED);
	if (--frame_ref[i] == 0)
		free_frames++;
}

unsigned pmm_refcount(uintptr_t pa)
{
	return frame_ref[pa / PAGE_SIZE];
}

size_t pmm_free_pages(void)
{
	return free_frames;
}

size_t pmm_total_pages(void)
{
	return total_frames;
}
