/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * The system console: a terminal that writes to both the VGA text screen
 * and the first serial port, and reads from both the keyboard and the
 * serial port.
 */
#include <tty.h>
#include <x86.h>

struct tty console_tty;

static void console_putc(struct tty *tty, char c)
{
	(void)tty;
	vga_putc(c);
	serial_putc(c);
}

void console_init(void)
{
	tty_init(&console_tty, "console", console_putc);
}

void console_input(char c)
{
	tty_input(&console_tty, c);
}

/* Kernel messages bypass the line discipline but get CR-LF line ends. */
void console_write_raw(const char *s, size_t n)
{
	uint32_t flags = irq_save();

	for (size_t i = 0; i < n; i++) {
		if (s[i] == '\n')
			console_putc(NULL, '\r');
		console_putc(NULL, s[i]);
	}
	irq_restore(flags);
}
