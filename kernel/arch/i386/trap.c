/* SPDX-License-Identifier: BSD-2-Clause */
#include <proc.h>
#include <syscall.h>
#include <trap.h>
#include <x86.h>

#define GATE_INT32	0x8e	/* present, DPL 0, 32-bit interrupt gate */
#define GATE_TRAP32	0x8f	/* present, DPL 0, 32-bit trap gate */
#define GATE_DPL3	0x60

struct gatedesc {
	uint16_t off_lo;
	uint16_t sel;
	uint8_t zero;
	uint8_t type;
	uint16_t off_hi;
} __packed;

struct idtr {
	uint16_t limit;
	uint32_t base;
} __packed;

extern const uint32_t trap_vectors[48];
extern const uint32_t syscall_vector;

static struct gatedesc idt[256];
static irq_handler_t irq_handlers[NR_IRQS];

static const char *const exception_names[] = {
	"divide error", "debug", "NMI", "breakpoint", "overflow",
	"bound range", "invalid opcode", "device not available",
	"double fault", "coprocessor overrun", "invalid TSS",
	"segment not present", "stack fault", "general protection",
	"page fault", "reserved", "x87 FPU error", "alignment check",
	"machine check", "SIMD exception",
};

static void set_gate(int vec, uint32_t handler, uint8_t type)
{
	idt[vec].off_lo = handler & 0xffff;
	idt[vec].sel = SEL(SEG_KCODE, 0);
	idt[vec].zero = 0;
	idt[vec].type = type;
	idt[vec].off_hi = handler >> 16;
}

void idt_init(void)
{
	struct idtr idtr;

	for (int i = 0; i < 48; i++)
		set_gate(i, trap_vectors[i], GATE_INT32);
	/*
	 * System calls use a trap gate so they run with interrupts enabled,
	 * and are the only gate reachable from ring 3.
	 */
	set_gate(T_SYSCALL, syscall_vector, GATE_TRAP32 | GATE_DPL3);
	/* int3 and into are also legal from user mode. */
	set_gate(T_BRKPT, trap_vectors[T_BRKPT], GATE_INT32 | GATE_DPL3);
	set_gate(T_OFLOW, trap_vectors[T_OFLOW], GATE_INT32 | GATE_DPL3);

	idtr.limit = sizeof(idt) - 1;
	idtr.base = (uint32_t)idt;
	__asm__ volatile("lidt %0" : : "m"(idtr));
}

void irq_register(int irq, irq_handler_t handler)
{
	assert(irq >= 0 && irq < NR_IRQS);
	irq_handlers[irq] = handler;
	pic_unmask(irq);
}

static void dump_frame(const struct trapframe *tf)
{
	printk("  eax=%08x ebx=%08x ecx=%08x edx=%08x\n",
	    tf->eax, tf->ebx, tf->ecx, tf->edx);
	printk("  esi=%08x edi=%08x ebp=%08x eip=%08x\n",
	    tf->esi, tf->edi, tf->ebp, tf->eip);
	printk("  cs=%04x eflags=%08x err=%08x cr2=%08x\n",
	    tf->cs, tf->eflags, tf->err, read_cr2());
	if (trap_from_user(tf))
		printk("  esp=%08x ss=%04x\n", tf->esp, tf->ss);
}

static int exception_signal(int trapno)
{
	switch (trapno) {
	case T_DIVIDE:
	case T_FPERR:
	case T_SIMDERR:
		return SIGFPE;
	case T_DEBUG:
	case T_BRKPT:
		return SIGTRAP;
	case T_ILLOP:
	case T_DEVICE:
		return SIGILL;
	case T_SEGNP:
	case T_STACK:
	case T_ALIGN:
		return SIGBUS;
	default:
		return SIGSEGV;
	}
}

static int exception_code(int trapno)
{
	switch (trapno) {
	case T_DIVIDE:	return FPE_INTDIV;
	case T_FPERR:
	case T_SIMDERR:	return FPE_FLTINV;
	case T_BRKPT:	return TRAP_BRKPT;
	case T_DEBUG:	return TRAP_TRACE;
	case T_ILLOP:	return ILL_ILLOPC;
	case T_DEVICE:	return ILL_COPROC;
	case T_ALIGN:	return BUS_ADRALN;
	case T_SEGNP:
	case T_STACK:	return BUS_ADRERR;
	default:	return SI_KERNEL;
	}
}

static void page_fault(struct trapframe *tf)
{
	uintptr_t va = read_cr2();
	bool write = tf->err & 2;

	if (va < USER_TOP && current &&
	    as_fault(&current->as, va, write) == 0)
		return;

	if (trap_from_user(tf)) {
		printk("%s[%d]: segfault at %08x eip %08x esp %08x err %x\n",
		    current->name, current->pid, va, tf->eip, tf->esp, tf->err);
		/* Error code bit 0: the page was present, so access was denied. */
		signal_force(current, SIGSEGV, (tf->err & 1) ? SEGV_ACCERR :
		    SEGV_MAPERR, va);
		return;
	}
	if (va < USER_TOP && current) {
		/*
		 * The kernel touched a user address that was valid when the
		 * system call checked it, and has since been unmapped by
		 * another thread.  There is no way to unwind the system call,
		 * so give it a scratch page to finish with and make the
		 * process take SIGSEGV when it returns.
		 */
		if (as_map_zero(&current->as, va, 1, PTE_U | PTE_W) == 0) {
			signal_force(current, SIGSEGV, SEGV_MAPERR, va);
			return;
		}
	}
	printk("kernel page fault at %08x (%s)\n", va,
	    write ? "write" : "read");
	dump_frame(tf);
	panic("unrecoverable page fault");
}

void trap(struct trapframe *tf)
{
	bool user = trap_from_user(tf);

	if (user)
		current->tf = tf;

	if (tf->trapno >= T_IRQ0 && tf->trapno < T_IRQ0 + NR_IRQS) {
		int irq = tf->trapno - T_IRQ0;

		/* IRQ 7 and 15 may be spurious; the PIC must not get an EOI. */
		if (irq == IRQ_TIMER)
			sched_tick(tf);
		else if (irq_handlers[irq])
			irq_handlers[irq]();
		pic_eoi(irq);
	} else if (tf->trapno == T_SYSCALL) {
		syscall_dispatch(tf);
	} else if (tf->trapno == T_PGFLT) {
		page_fault(tf);
	} else if (user) {
		printk("%s[%d]: trap %u at eip %08x\n", current->name,
		    current->pid, tf->trapno, tf->eip);
		signal_force(current, exception_signal(tf->trapno),
		    exception_code(tf->trapno), tf->eip);
	} else {
		const char *name = tf->trapno < ARRAY_SIZE(exception_names) ?
		    exception_names[tf->trapno] : "unknown";

		printk("kernel trap %u (%s)\n", tf->trapno, name);
		dump_frame(tf);
		panic("unexpected trap in kernel mode");
	}

	if (user) {
		if (need_resched)
			yield();
		signal_deliver(tf);
	}
}
