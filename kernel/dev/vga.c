/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * VGA 80x25 text console with a subset of ANSI/VT100 escape sequences:
 * cursor movement (A B C D H f), erasing (J K) and colours (m).
 *
 * The console can be put into graphics mode (KDSETMODE), which hands the
 * screen to the frame buffer (dev/fb.c).  Text output then goes to a
 * shadow buffer.  The frame buffer overwrites video memory, including
 * the font in plane 2, so the register state, palette and font are saved
 * at boot and put back when the console returns to text mode.
 */
#include <mm.h>
#include <tty.h>
#include <x86.h>

#define COLS		80
#define ROWS		25
#define VGA_PHYS	0xb8000
#define CRTC_INDEX	0x3d4
#define CRTC_DATA	0x3d5
#define MAX_PARAMS	8

enum { S_NORMAL, S_ESC, S_CSI };

static uint16_t *const text_mem = (uint16_t *)(KERNEL_BASE + VGA_PHYS);
static uint16_t shadow[COLS * ROWS];
static uint16_t *screen = text_mem;	/* shadow while in graphics mode */
static bool graphics;
static int row, col;
static uint8_t attr = 0x07;
static bool reverse;
static uint8_t fg = 7, bg = 0;
static bool bright;

static int state = S_NORMAL;
static int params[MAX_PARAMS];
static int nparams;

/* ANSI colour order differs from the VGA palette. */
static const uint8_t ansi_to_vga[8] = { 0, 4, 2, 6, 1, 5, 3, 7 };

static void update_attr(void)
{
	uint8_t f = fg | (bright ? 8 : 0), b = bg;

	attr = reverse ? (f << 4 | b) : (b << 4 | f);
}

static inline uint16_t blank(void)
{
	return (uint16_t)attr << 8 | ' ';
}

static void move_cursor(void)
{
	uint16_t pos = row * COLS + col;

	if (graphics)
		return;
	outb(CRTC_INDEX, 0x0f);
	outb(CRTC_DATA, pos & 0xff);
	outb(CRTC_INDEX, 0x0e);
	outb(CRTC_DATA, pos >> 8);
}

static void clear(int from, int to)
{
	for (int i = from; i < to; i++)
		screen[i] = blank();
}

static void scroll(void)
{
	memmove(screen, screen + COLS, (ROWS - 1) * COLS * sizeof(*screen));
	clear((ROWS - 1) * COLS, ROWS * COLS);
	row = ROWS - 1;
}

/* Text mode hardware state, captured at boot. */
#define SEQ_INDEX	0x3c4
#define SEQ_DATA	0x3c5
#define GC_INDEX	0x3ce
#define GC_DATA		0x3cf
#define ATTR_INDEX	0x3c0
#define ATTR_READ	0x3c1
#define MISC_WRITE	0x3c2
#define MISC_READ	0x3cc
#define INPUT_STATUS	0x3da
#define DAC_READ_INDEX	0x3c7
#define DAC_WRITE_INDEX	0x3c8
#define DAC_DATA	0x3c9
#define FONT_BYTES	(256 * 32)	/* 32-byte slot per glyph */

static struct {
	uint8_t	misc;
	uint8_t	seq[5];
	uint8_t	crtc[25];
	uint8_t	gc[9];
	uint8_t	attr[21];
	uint8_t	dac[256 * 3];
	uint8_t	font[FONT_BYTES];
} saved;

static uint8_t reg_read(uint16_t index_port, uint8_t index)
{
	outb(index_port, index);
	return inb(index_port + 1);
}

static void reg_write(uint16_t index_port, uint8_t index, uint8_t val)
{
	outb(index_port, index);
	outb(index_port + 1, val);
}

/* Map plane 2, where the font lives, flat at 0xa0000. */
static void select_font_plane(void)
{
	reg_write(SEQ_INDEX, 2, 0x04);		/* write plane 2 */
	reg_write(SEQ_INDEX, 4, 0x07);		/* sequential, no odd/even */
	reg_write(GC_INDEX, 4, 0x02);		/* read plane 2 */
	reg_write(GC_INDEX, 5, 0x00);		/* no odd/even */
	reg_write(GC_INDEX, 6, 0x04);		/* 64 KiB at 0xa0000 */
}

static void restore_planes(void)
{
	reg_write(SEQ_INDEX, 2, saved.seq[2]);
	reg_write(SEQ_INDEX, 4, saved.seq[4]);
	reg_write(GC_INDEX, 4, saved.gc[4]);
	reg_write(GC_INDEX, 5, saved.gc[5]);
	reg_write(GC_INDEX, 6, saved.gc[6]);
}

static void save_text_mode(void)
{
	saved.misc = inb(MISC_READ);
	for (unsigned i = 0; i < ARRAY_SIZE(saved.seq); i++)
		saved.seq[i] = reg_read(SEQ_INDEX, i);
	for (unsigned i = 0; i < ARRAY_SIZE(saved.crtc); i++)
		saved.crtc[i] = reg_read(CRTC_INDEX, i);
	for (unsigned i = 0; i < ARRAY_SIZE(saved.gc); i++)
		saved.gc[i] = reg_read(GC_INDEX, i);
	for (unsigned i = 0; i < ARRAY_SIZE(saved.attr); i++) {
		inb(INPUT_STATUS);		/* reset the index flip-flop */
		outb(ATTR_INDEX, i);
		saved.attr[i] = inb(ATTR_READ);
	}
	inb(INPUT_STATUS);
	outb(ATTR_INDEX, 0x20);			/* video back on */
	outb(DAC_READ_INDEX, 0);
	for (unsigned i = 0; i < sizeof(saved.dac); i++)
		saved.dac[i] = inb(DAC_DATA);

	select_font_plane();
	memcpy(saved.font, (void *)(KERNEL_BASE + 0xa0000), FONT_BYTES);
	restore_planes();
}

static void restore_text_mode(void)
{
	outb(MISC_WRITE, saved.misc);
	reg_write(SEQ_INDEX, 0, 0x01);		/* synchronous reset */
	for (unsigned i = 1; i < ARRAY_SIZE(saved.seq); i++)
		reg_write(SEQ_INDEX, i, saved.seq[i]);
	reg_write(SEQ_INDEX, 0, 0x03);
	/* Unlock CRTC registers 0-7 before writing them. */
	reg_write(CRTC_INDEX, 0x11, saved.crtc[0x11] & 0x7f);
	for (unsigned i = 0; i < ARRAY_SIZE(saved.crtc); i++)
		reg_write(CRTC_INDEX, i, i == 0x11 ? saved.crtc[i] & 0x7f :
		    saved.crtc[i]);
	reg_write(CRTC_INDEX, 0x11, saved.crtc[0x11]);
	for (unsigned i = 0; i < ARRAY_SIZE(saved.gc); i++)
		reg_write(GC_INDEX, i, saved.gc[i]);
	for (unsigned i = 0; i < ARRAY_SIZE(saved.attr); i++) {
		inb(INPUT_STATUS);
		outb(ATTR_INDEX, i);
		outb(ATTR_INDEX, saved.attr[i]);
	}
	inb(INPUT_STATUS);
	outb(ATTR_INDEX, 0x20);
	outb(DAC_WRITE_INDEX, 0);
	for (unsigned i = 0; i < sizeof(saved.dac); i++)
		outb(DAC_DATA, saved.dac[i]);

	select_font_plane();
	memcpy((void *)(KERNEL_BASE + 0xa0000), saved.font, FONT_BYTES);
	restore_planes();
}

/*
 * Switch between text and graphics mode.  Returns -ENODEV if there is no
 * frame buffer to show.
 */
int vga_set_graphics(bool on)
{
	uint32_t flags;

	if (on == graphics)
		return 0;
	if (on && !fb_present())
		return -ENODEV;
	flags = irq_save();
	if (on) {
		memcpy(shadow, text_mem, sizeof(shadow));
		screen = shadow;
		graphics = true;
		fb_show(true);
	} else {
		fb_show(false);
		restore_text_mode();
		memcpy(text_mem, shadow, sizeof(shadow));
		screen = text_mem;
		graphics = false;
		move_cursor();
	}
	irq_restore(flags);
	return 0;
}

bool vga_graphics(void)
{
	return graphics;
}

void vga_init(void)
{
	save_text_mode();
	update_attr();
	clear(0, ROWS * COLS);
	row = col = 0;
	move_cursor();
}

static int param(int i, int def)
{
	return (i < nparams && params[i] > 0) ? params[i] : def;
}

static void sgr(void)
{
	if (nparams == 0)
		nparams = 1, params[0] = 0;
	for (int i = 0; i < nparams; i++) {
		int p = params[i];
		if (p == 0) {
			fg = 7, bg = 0;
			bright = reverse = false;
		} else if (p == 1) {
			bright = true;
		} else if (p == 7) {
			reverse = true;
		} else if (p == 22) {
			bright = false;
		} else if (p == 27) {
			reverse = false;
		} else if (p >= 30 && p <= 37) {
			fg = ansi_to_vga[p - 30];
		} else if (p == 39) {
			fg = 7;
		} else if (p >= 40 && p <= 47) {
			bg = ansi_to_vga[p - 40];
		} else if (p == 49) {
			bg = 0;
		}
	}
	update_attr();
}

static void csi(char cmd)
{
	switch (cmd) {
	case 'A':
		row = MAX(0, row - param(0, 1));
		break;
	case 'B':
		row = MIN(ROWS - 1, row + param(0, 1));
		break;
	case 'C':
		col = MIN(COLS - 1, col + param(0, 1));
		break;
	case 'D':
		col = MAX(0, col - param(0, 1));
		break;
	case 'H':
	case 'f':
		row = MIN(ROWS, param(0, 1)) - 1;
		col = MIN(COLS, param(1, 1)) - 1;
		break;
	case 'J':
		if (param(0, 0) == 2 || param(0, 0) == 3)
			clear(0, ROWS * COLS);
		else if (param(0, 0) == 1)
			clear(0, row * COLS + col + 1);
		else
			clear(row * COLS + col, ROWS * COLS);
		break;
	case 'K':
		if (param(0, 0) == 2)
			clear(row * COLS, (row + 1) * COLS);
		else if (param(0, 0) == 1)
			clear(row * COLS, row * COLS + col + 1);
		else
			clear(row * COLS + col, (row + 1) * COLS);
		break;
	case 'm':
		sgr();
		break;
	}
}

void vga_putc(char c)
{
	switch (state) {
	case S_ESC:
		if (c == '[') {
			state = S_CSI;
			nparams = 0;
			memset(params, 0, sizeof(params));
		} else {
			state = S_NORMAL;
		}
		return;
	case S_CSI:
		if (c >= '0' && c <= '9') {
			if (nparams == 0)
				nparams = 1;
			params[nparams - 1] = params[nparams - 1] * 10 +
			    (c - '0');
		} else if (c == ';') {
			if (nparams == 0)
				nparams = 1;
			if (nparams < MAX_PARAMS)
				nparams++;
		} else if (c == '?') {
			/* private modes are accepted and ignored */
		} else {
			csi(c);
			state = S_NORMAL;
			move_cursor();
		}
		return;
	}

	switch (c) {
	case '\033':
		state = S_ESC;
		return;
	case '\n':
		row++;
		break;
	case '\r':
		col = 0;
		break;
	case '\b':
		if (col > 0)
			col--;
		break;
	case '\t':
		col = (col | 7) + 1;
		break;
	case '\a':
		return;
	default:
		if ((unsigned char)c < 0x20)
			return;
		screen[row * COLS + col] = (uint16_t)attr << 8 |
		    (unsigned char)c;
		col++;
		break;
	}
	if (col >= COLS) {
		col = 0;
		row++;
	}
	if (row >= ROWS)
		scroll();
	move_cursor();
}
