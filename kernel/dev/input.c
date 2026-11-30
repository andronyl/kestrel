/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * Raw input devices for programs that do their own keyboard and pointer
 * handling, such as an X server.
 *
 *   /dev/kbd    PS/2 scan codes (set 1), one byte each, exactly as the
 *               keyboard sends them.  While it is open the console gets
 *               no keyboard input.  One opener at a time.
 *   /dev/mouse  PS/2 mouse packets, always four bytes: the three standard
 *               bytes plus a wheel byte (a signed count, 0 for a mouse
 *               without a wheel).  Reads return whole packets.
 *
 * Both devices sit behind the i8042 keyboard controller.
 */
#include <proc.h>
#include <trap.h>
#include <tty.h>
#include <vfs.h>
#include <x86.h>

#include <abi/fcntl.h>
#include <abi/poll.h>

#define I8042_DATA	0x60
#define I8042_STATUS	0x64
#define I8042_CMD	0x64
#define STATUS_OUT_FULL	0x01
#define STATUS_IN_FULL	0x02
#define STATUS_AUX	0x20

#define IRQ_MOUSE	12
#define QUEUE_SIZE	1024	/* a power of two */

struct queue {
	uint8_t		buf[QUEUE_SIZE];
	unsigned	head, tail;	/* free-running */
	bool		open;
};

static struct queue kbdq, mouseq;
static bool mouse_present, mouse_wheel;

static unsigned queue_len(const struct queue *q)
{
	return q->head - q->tail;
}

static void queue_put(struct queue *q, uint8_t c)
{
	if (queue_len(q) < QUEUE_SIZE)
		q->buf[q->head++ % QUEUE_SIZE] = c;
}

/* Read up to n bytes, in multiples of unit, sleeping until some arrive. */
static ssize_t queue_read(struct queue *q, struct file *f, uint8_t *buf,
    size_t n, unsigned unit)
{
	size_t done = 0;
	int err;

	n -= n % unit;
	if (n == 0)
		return -EINVAL;
	for (;;) {
		uint32_t flags = irq_save();
		while (done < n && queue_len(q) >= unit)
			for (unsigned i = 0; i < unit; i++)
				buf[done++] = q->buf[q->tail++ % QUEUE_SIZE];
		irq_restore(flags);
		if (done)
			return done;
		if (f->flags & O_NONBLOCK)
			return -EAGAIN;
		if ((err = sleep_on(q, true)) != 0)
			return err;
	}
}

/* Keyboard */

/* Called by the keyboard interrupt; true if the scan code was taken. */
bool kbd_raw_input(uint8_t sc)
{
	if (!kbdq.open)
		return false;
	queue_put(&kbdq, sc);
	wakeup(&kbdq);
	return true;
}

static int kbd_open(struct inode *ino, struct file *f)
{
	uint32_t flags = irq_save();
	(void)ino, (void)f;

	if (kbdq.open) {
		irq_restore(flags);
		return -EBUSY;
	}
	kbdq.open = true;
	kbdq.head = kbdq.tail = 0;
	irq_restore(flags);
	return 0;
}

static void kbd_release(struct file *f)
{
	(void)f;
	kbdq.open = false;
	kbd_reset_state();	/* forget modifiers held while raw */
}

static ssize_t kbd_read(struct file *f, void *buf, size_t n, off_t *off)
{
	(void)off;
	return queue_read(&kbdq, f, buf, n, 1);
}

static int kbd_poll(struct file *f)
{
	(void)f;
	return queue_len(&kbdq) ? POLLIN : 0;
}

const struct file_ops kbd_fops = {
	.open = kbd_open,
	.release = kbd_release,
	.read = kbd_read,
	.poll = kbd_poll,
};

/* Mouse */

static uint8_t packet[4];
static unsigned packet_len;

static void mouse_irq(void)
{
	uint8_t c;

	if (!(inb(I8042_STATUS) & STATUS_OUT_FULL))
		return;
	c = inb(I8042_DATA);
	/* Bit 3 of the first byte is always set; use it to resynchronise. */
	if (packet_len == 0 && !(c & 0x08))
		return;
	packet[packet_len++] = c;
	if (packet_len < (mouse_wheel ? 4u : 3u))
		return;
	packet_len = 0;
	if (!mouseq.open || queue_len(&mouseq) > QUEUE_SIZE - 4)
		return;
	for (unsigned i = 0; i < 4; i++)
		queue_put(&mouseq, i < 3 || mouse_wheel ? packet[i] : 0);
	wakeup(&mouseq);
}

static int mouse_open(struct inode *ino, struct file *f)
{
	uint32_t flags = irq_save();
	(void)ino, (void)f;

	if (!mouse_present) {
		irq_restore(flags);
		return -ENXIO;
	}
	if (!mouseq.open)
		mouseq.head = mouseq.tail = 0;
	mouseq.open = true;
	irq_restore(flags);
	return 0;
}

static void mouse_release(struct file *f)
{
	(void)f;
	mouseq.open = false;
}

static ssize_t mouse_read(struct file *f, void *buf, size_t n, off_t *off)
{
	(void)off;
	return queue_read(&mouseq, f, buf, n, 4);
}

static int mouse_poll(struct file *f)
{
	(void)f;
	return queue_len(&mouseq) >= 4 ? POLLIN : 0;
}

const struct file_ops mouse_fops = {
	.open = mouse_open,
	.release = mouse_release,
	.read = mouse_read,
	.poll = mouse_poll,
};

/* Controller set-up, done by polling before interrupts are enabled. */

static bool wait_write(void)
{
	for (int i = 0; i < 100000; i++)
		if (!(inb(I8042_STATUS) & STATUS_IN_FULL))
			return true;
	return false;
}

static int read_byte(void)
{
	for (int i = 0; i < 100000; i++)
		if (inb(I8042_STATUS) & STATUS_OUT_FULL)
			return inb(I8042_DATA);
	return -1;
}

static void controller_cmd(uint8_t cmd)
{
	wait_write();
	outb(I8042_CMD, cmd);
}

/* Send a byte to the mouse and wait for its acknowledgement. */
static bool mouse_cmd(uint8_t c)
{
	controller_cmd(0xd4);		/* next data byte goes to the aux port */
	wait_write();
	outb(I8042_DATA, c);
	return read_byte() == 0xfa;
}

void mouse_init(void)
{
	int config, id;

	controller_cmd(0xa8);		/* enable the aux port */
	controller_cmd(0x20);		/* read the configuration byte */
	if ((config = read_byte()) < 0)
		return;
	config |= 0x02;			/* aux interrupt on */
	config &= ~0x20;		/* aux clock on */
	controller_cmd(0x60);
	wait_write();
	outb(I8042_DATA, config);

	if (!mouse_cmd(0xf6))		/* defaults */
		return;
	/*
	 * The IntelliMouse handshake: sample rates 200, 100, 80 make a
	 * wheel mouse report ID 3 and send four-byte packets.
	 */
	mouse_cmd(0xf3); mouse_cmd(200);
	mouse_cmd(0xf3); mouse_cmd(100);
	mouse_cmd(0xf3); mouse_cmd(80);
	if (mouse_cmd(0xf2) && (id = read_byte()) == 3)
		mouse_wheel = true;
	if (!mouse_cmd(0xf4))		/* start reporting */
		return;
	mouse_present = true;
	irq_register(IRQ_MOUSE, mouse_irq);
	printk("mouse: PS/2%s\n", mouse_wheel ? " with wheel" : "");
}
