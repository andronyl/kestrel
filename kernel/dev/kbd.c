/* SPDX-License-Identifier: BSD-2-Clause */
/* PS/2 keyboard, scan code set 1, US layout. */
#include <proc.h>
#include <trap.h>
#include <tty.h>
#include <x86.h>

#define KBD_DATA	0x60
#define KBD_STATUS	0x64

#define SC_LCTRL	0x1d
#define SC_LSHIFT	0x2a
#define SC_RSHIFT	0x36
#define SC_LALT		0x38
#define SC_CAPS		0x3a
#define SC_RELEASE	0x80
#define SC_EXTENDED	0xe0

static const char normal_map[128] = {
	0, 033, '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '-', '=',
	0x7f, '\t', 'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p', '[', ']',
	'\r', 0, 'a', 's', 'd', 'f', 'g', 'h', 'j', 'k', 'l', ';', '\'', '`',
	0, '\\', 'z', 'x', 'c', 'v', 'b', 'n', 'm', ',', '.', '/', 0, '*',
	0, ' ',
};

static const char shift_map[128] = {
	0, 033, '!', '@', '#', '$', '%', '^', '&', '*', '(', ')', '_', '+',
	0x7f, '\t', 'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P', '{', '}',
	'\r', 0, 'A', 'S', 'D', 'F', 'G', 'H', 'J', 'K', 'L', ':', '"', '~',
	0, '|', 'Z', 'X', 'C', 'V', 'B', 'N', 'M', '<', '>', '?', 0, '*',
	0, ' ',
};

static bool shift, ctrl, alt, caps, extended;

static void send(const char *s)
{
	while (*s)
		console_input(*s++);
}

static void extended_key(uint8_t sc)
{
	switch (sc) {
	case 0x48: send("\033[A"); break;	/* up */
	case 0x50: send("\033[B"); break;	/* down */
	case 0x4d: send("\033[C"); break;	/* right */
	case 0x4b: send("\033[D"); break;	/* left */
	case 0x47: send("\033[H"); break;	/* home */
	case 0x4f: send("\033[F"); break;	/* end */
	case 0x53: send("\033[3~"); break;	/* delete */
	case 0x1c: console_input('\r'); break;	/* keypad enter */
	case 0x35: console_input('/'); break;	/* keypad slash */
	}
}

void kbd_reset_state(void)
{
	shift = ctrl = alt = extended = false;
}

static void kbd_irq(void)
{
	uint8_t status = inb(KBD_STATUS);

	/* Mouse bytes share the port; the mouse interrupt reads those. */
	if (!(status & 1) || (status & 0x20))
		return;

	uint8_t sc = inb(KBD_DATA);

	if (kbd_raw_input(sc))
		return;

	if (sc == SC_EXTENDED) {
		extended = true;
		return;
	}

	bool release = sc & SC_RELEASE;
	sc &= ~SC_RELEASE;

	switch (sc) {
	case SC_LSHIFT:
	case SC_RSHIFT:
		if (!extended)
			shift = !release;
		extended = false;
		return;
	case SC_LCTRL:
		ctrl = !release;
		extended = false;
		return;
	case SC_LALT:
		alt = !release;
		extended = false;
		return;
	}

	if (release) {
		extended = false;
		return;
	}
	if (sc == 0x54 && alt) {		/* Alt+SysRq */
		extended = false;
		proc_dump();
		return;
	}
	if (extended) {
		extended = false;
		extended_key(sc);
		return;
	}
	if (sc == SC_CAPS) {
		caps = !caps;
		return;
	}
	if (sc >= sizeof(normal_map))
		return;

	char c = shift ? shift_map[sc] : normal_map[sc];
	if (!c)
		return;
	if (caps && ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')))
		c ^= 0x20;
	if (ctrl) {
		if (c >= '@' && c <= '~')
			c &= 0x1f;
		else if (c == ' ')
			c = 0;
	}
	if (alt)
		console_input('\033');
	console_input(c);
}

void kbd_init(void)
{
	/* Drain anything the firmware left in the output buffer. */
	while (inb(KBD_STATUS) & 1)
		inb(KBD_DATA);
	irq_register(IRQ_KBD, kbd_irq);
}
