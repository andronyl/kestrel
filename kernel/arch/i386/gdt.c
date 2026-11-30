/* SPDX-License-Identifier: BSD-2-Clause */
#include <x86.h>

struct segdesc {
	uint16_t limit_lo;
	uint16_t base_lo;
	uint8_t base_mid;
	uint8_t access;
	uint8_t limit_hi_flags;
	uint8_t base_hi;
} __packed;

struct dtr {
	uint16_t limit;
	uint32_t base;
} __packed;

#define ACC_PRESENT	0x80
#define ACC_DPL(d)	((d) << 5)
#define ACC_SEG		0x10	/* code/data (not system) */
#define ACC_CODE	0x0a	/* execute/read */
#define ACC_DATA	0x02	/* read/write */
#define ACC_TSS32	0x09	/* available 32-bit TSS */

#define FLG_4K		0x80
#define FLG_32BIT	0x40

static struct segdesc gdt[NSEGS];
static struct tss tss;

static void set_seg(int i, uint32_t base, uint32_t limit, uint8_t access,
    uint8_t flags)
{
	gdt[i].limit_lo = limit & 0xffff;
	gdt[i].base_lo = base & 0xffff;
	gdt[i].base_mid = (base >> 16) & 0xff;
	gdt[i].access = access;
	gdt[i].limit_hi_flags = ((limit >> 16) & 0x0f) | flags;
	gdt[i].base_hi = (base >> 24) & 0xff;
}

void gdt_init(void)
{
	struct dtr gdtr;

	set_seg(SEG_KCODE, 0, 0xfffff,
	    ACC_PRESENT | ACC_DPL(0) | ACC_SEG | ACC_CODE, FLG_4K | FLG_32BIT);
	set_seg(SEG_KDATA, 0, 0xfffff,
	    ACC_PRESENT | ACC_DPL(0) | ACC_SEG | ACC_DATA, FLG_4K | FLG_32BIT);
	set_seg(SEG_UCODE, 0, 0xfffff,
	    ACC_PRESENT | ACC_DPL(3) | ACC_SEG | ACC_CODE, FLG_4K | FLG_32BIT);
	set_seg(SEG_UDATA, 0, 0xfffff,
	    ACC_PRESENT | ACC_DPL(3) | ACC_SEG | ACC_DATA, FLG_4K | FLG_32BIT);

	gdt_set_tls(0);

	tss.ss0 = SEL(SEG_KDATA, 0);
	/* An I/O map base beyond the limit denies all port access to ring 3. */
	tss.iomap_base = sizeof(tss);
	set_seg(SEG_TSS, (uint32_t)&tss, sizeof(tss) - 1,
	    ACC_PRESENT | ACC_TSS32, 0);

	gdtr.limit = sizeof(gdt) - 1;
	gdtr.base = (uint32_t)gdt;
	__asm__ volatile(
		"lgdt %0\n\t"
		"ljmp %1, $1f\n"
		"1:\n\t"
		"movw %w2, %%ds\n\t"
		"movw %w2, %%es\n\t"
		"movw %w2, %%fs\n\t"
		"movw %w2, %%gs\n\t"
		"movw %w2, %%ss\n\t"
		: : "m"(gdtr), "i"(SEL(SEG_KCODE, 0)), "r"(SEL(SEG_KDATA, 0))
		: "memory");
	__asm__ volatile("ltr %w0" : : "r"(SEL(SEG_TSS, 0)));
}

/* Point the user TLS segment at the running thread's thread pointer. */
void gdt_set_tls(uintptr_t base)
{
	set_seg(SEG_UTLS, base, 0xfffff,
	    ACC_PRESENT | ACC_DPL(3) | ACC_SEG | ACC_DATA, FLG_4K | FLG_32BIT);
}

void tss_set_kernel_stack(uintptr_t esp0)
{
	tss.esp0 = esp0;
}
