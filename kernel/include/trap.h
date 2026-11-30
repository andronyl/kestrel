/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _TRAP_H
#define _TRAP_H

#include <kernel.h>

/* CPU exception vectors */
#define T_DIVIDE	0
#define T_DEBUG		1
#define T_NMI		2
#define T_BRKPT		3
#define T_OFLOW		4
#define T_BOUND		5
#define T_ILLOP		6
#define T_DEVICE	7
#define T_DBLFLT	8
#define T_TSS		10
#define T_SEGNP		11
#define T_STACK		12
#define T_GPFLT		13
#define T_PGFLT		14
#define T_FPERR		16
#define T_ALIGN		17
#define T_MCHK		18
#define T_SIMDERR	19

#define T_IRQ0		32
#define T_SYSCALL	0x80

#define IRQ_TIMER	0
#define IRQ_KBD		1
#define IRQ_COM1	4
#define NR_IRQS		16

/*
 * Register state saved on the kernel stack on every trap.  The layout is
 * dictated by arch/i386/entry.S; do not reorder.
 */
struct trapframe {
	uint32_t gs, fs, es, ds;
	uint32_t edi, esi, ebp, oesp, ebx, edx, ecx, eax;
	uint32_t trapno, err;
	uint32_t eip, cs, eflags;
	/* Present only when the trap came from user mode. */
	uint32_t esp, ss;
};

static inline bool trap_from_user(const struct trapframe *tf)
{
	return (tf->cs & 3) == 3;
}

typedef void (*irq_handler_t)(void);

void idt_init(void);
void irq_register(int irq, irq_handler_t handler);
void pic_init(void);
void pic_unmask(int irq);
void pic_eoi(int irq);
void trap(struct trapframe *tf);
void trap_return(void);

/* arch/i386/pit.c */
#define HZ	100
extern volatile uint64_t ticks;
void pit_init(void);

#endif
