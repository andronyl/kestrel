/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _TTY_H
#define _TTY_H

#include <kernel.h>

#include <abi/termios.h>

#define TTY_BUF_SIZE	1024
#define TTY_LINE_MAX	512

struct file;

/*
 * A terminal: a termios line discipline sitting between a character
 * device driver (below) and processes (above).
 */
struct tty {
	const char		*name;
	struct __k_termios	termios;
	struct __k_winsize	winsize;
	pid_t			pgrp;		/* foreground process group */
	pid_t			sid;		/* controlling session, or 0 */

	/* Bytes ready to be read.  Each slot carries a "line end" flag. */
	uint16_t		rbuf[TTY_BUF_SIZE];
	unsigned		rhead, rtail;
	unsigned		lines;		/* delimiters in rbuf */

	/* The line being edited in canonical mode. */
	char			line[TTY_LINE_MAX];
	unsigned		line_len;
	unsigned		column;		/* for erasing tabs */

	/* Driver output.  Must be callable from interrupt context. */
	void			(*putc)(struct tty *tty, char c);
	/*
	 * Optional: how many bytes putc can take now.  tty_write() waits
	 * on &tty->column for room when this returns too little.
	 */
	unsigned		(*write_room)(struct tty *tty);
	void			*driver;	/* the driver's own state */
	bool			hungup;		/* the other side has gone */
	bool			stopped;	/* output held: ^S, or tcflow() */
};

void tty_init(struct tty *tty, const char *name,
    void (*putc)(struct tty *, char));
void tty_input(struct tty *tty, char c);
void tty_hangup(struct tty *tty);
unsigned tty_input_room(struct tty *tty);
int tty_open(struct tty *tty, struct file *f);
ssize_t tty_read(struct file *f, void *buf, size_t n, off_t *off);
ssize_t tty_write(struct file *f, const void *buf, size_t n, off_t *off);
int tty_ioctl(struct file *f, unsigned long req, void *arg);
int tty_poll(struct file *f);

/* dev/console.c */
extern struct tty console_tty;
void console_init(void);
void console_input(char c);
void console_write_raw(const char *s, size_t n);

/* dev/vga.c */
void vga_init(void);
void vga_putc(char c);
int vga_set_graphics(bool on);
bool vga_graphics(void);

/* dev/fb.c */
void fb_init(void);
bool fb_present(void);
void fb_show(bool on);
extern const struct file_ops fb_fops;

/* dev/pty.c */
extern const struct file_ops ptmx_fops;
struct inode *pty_lookup(const char *name, size_t len);
struct inode *pty_next(int *pos);

/* dev/input.c */
void mouse_init(void);
bool kbd_raw_input(uint8_t sc);
extern const struct file_ops kbd_fops, mouse_fops;

/* dev/serial.c */
void serial_init(void);
void serial_putc(char c);
void serial_enable_irq(void);

/* dev/kbd.c */
void kbd_init(void);
void kbd_reset_state(void);

#endif
