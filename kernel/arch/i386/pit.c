/* SPDX-License-Identifier: BSD-2-Clause */
/* 8253/8254 programmable interval timer, channel 0. */
#include <trap.h>
#include <x86.h>

#define PIT_CH0		0x40
#define PIT_CMD		0x43
#define PIT_FREQ	1193182

volatile uint64_t ticks;

void pit_init(void)
{
	uint16_t divisor = PIT_FREQ / HZ;

	outb(PIT_CMD, 0x34);	/* channel 0, lo/hi byte, rate generator */
	outb(PIT_CH0, divisor & 0xff);
	outb(PIT_CH0, divisor >> 8);
	pic_unmask(IRQ_TIMER);
}
