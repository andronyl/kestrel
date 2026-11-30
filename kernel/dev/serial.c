/* SPDX-License-Identifier: BSD-2-Clause */
/* 16550 UART on COM1. */
#include <trap.h>
#include <tty.h>
#include <x86.h>

#define COM1		0x3f8
#define REG_DATA	0
#define REG_IER		1
#define REG_DLL		0
#define REG_DLH		1
#define REG_FCR		2
#define REG_LCR		3
#define REG_MCR		4
#define REG_LSR		5

#define LCR_8N1		0x03
#define LCR_DLAB	0x80
#define MCR_DTR		0x01
#define MCR_RTS		0x02
#define MCR_OUT2	0x08	/* gates the IRQ line on PCs */
#define LSR_DR		0x01
#define LSR_THRE	0x20
#define IER_RDA		0x01

static bool present;

static void serial_irq(void)
{
	while (inb(COM1 + REG_LSR) & LSR_DR)
		console_input(inb(COM1 + REG_DATA));
}

void serial_init(void)
{
	outb(COM1 + REG_IER, 0);
	outb(COM1 + REG_LCR, LCR_DLAB);
	outb(COM1 + REG_DLL, 1);	/* 115200 baud */
	outb(COM1 + REG_DLH, 0);
	outb(COM1 + REG_LCR, LCR_8N1);
	outb(COM1 + REG_FCR, 0xc7);	/* enable and clear FIFOs */
	outb(COM1 + REG_MCR, MCR_DTR | MCR_RTS | MCR_OUT2);

	/* A missing UART reads back as all ones. */
	present = inb(COM1 + REG_LSR) != 0xff;
}

void serial_enable_irq(void)
{
	if (!present)
		return;
	irq_register(IRQ_COM1, serial_irq);
	outb(COM1 + REG_IER, IER_RDA);
}

void serial_putc(char c)
{
	if (!present)
		return;
	for (int spin = 0; spin < 100000; spin++)
		if (inb(COM1 + REG_LSR) & LSR_THRE)
			break;
	outb(COM1 + REG_DATA, c);
}
