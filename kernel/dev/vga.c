/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * VGA 80x25 text console with a subset of ANSI/VT100 escape sequences:
 * cursor movement (A B C D H f), erasing (J K) and colours (m).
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

static uint16_t *const screen = (uint16_t *)(KERNEL_BASE + VGA_PHYS);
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

void vga_init(void)
{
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
