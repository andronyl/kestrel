/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * Pseudo-terminals.  Opening /dev/ptmx creates a pair and returns the
 * master; the slave appears as /dev/pts/N.  The slave is an ordinary
 * terminal (dev/tty.c) whose driver writes into a buffer that the master
 * reads, and what the master writes is the slave's input.
 *
 * As on other systems, the slave starts locked: the master's owner calls
 * unlockpt() (TIOCSPTLCK) before anyone may open it.
 */
#include <proc.h>
#include <tty.h>
#include <vfs.h>

#include <abi/fcntl.h>
#include <abi/poll.h>
#include <abi/socket.h>

#define NPTY		32
#define MASTER_BUF	4096	/* a power of two */

#define TIOCGPTN	0x80045430
#define TIOCSPTLCK	0x40045431

struct pty {
	bool		used;
	int		index;
	char		name[12];	/* "pts/N" */
	struct tty	tty;
	char		buf[MASTER_BUF];	/* slave output, for the master */
	unsigned	head, tail;
	bool		master_open;
	unsigned	slave_opens;
	bool		slave_ever_opened;
	bool		locked;
	struct inode	*inode;		/* /dev/pts/N */
};

static struct pty ptys[NPTY];
static const struct file_ops master_fops, slave_fops;

static unsigned buffered(const struct pty *p)
{
	return p->head - p->tail;
}

static void slave_putc(struct tty *tty, char c)
{
	struct pty *p = tty->driver;

	if (buffered(p) < MASTER_BUF)
		p->buf[p->head++ % MASTER_BUF] = c;
	wakeup(p);
}

static unsigned slave_room(struct tty *tty)
{
	struct pty *p = tty->driver;

	return MASTER_BUF - buffered(p);
}

static void pty_free(struct pty *p)
{
	struct inode *ino = p->inode;

	p->inode = NULL;
	p->used = false;
	if (ino) {
		ino->nlink = 0;
		iput(ino);
	}
}

/* /dev/ptmx */

static int ptmx_open(struct inode *ino, struct file *f)
{
	struct pty *p = NULL;
	(void)ino;

	for (int i = 0; i < NPTY; i++) {
		if (!ptys[i].used) {
			p = &ptys[i];
			break;
		}
	}
	if (!p)
		return -ENOSPC;
	memset(p, 0, sizeof(*p));
	p->index = p - ptys;
	snprintf(p->name, sizeof(p->name), "pts/%d", p->index);
	tty_init(&p->tty, p->name, slave_putc);
	p->tty.write_room = slave_room;
	p->tty.driver = p;
	p->tty.winsize.ws_row = 24;

	p->inode = inode_alloc(DEV_DEVFS, S_IFCHR | 0620);
	if (!p->inode)
		return -ENOMEM;
	p->inode->nlink = 1;
	p->inode->rdev = MKDEV(136, p->index);
	p->inode->fops = &slave_fops;
	p->inode->priv = p;
	p->used = p->master_open = p->locked = true;

	f->fops = &master_fops;
	f->priv = p;
	return 0;
}

static void master_release(struct file *f)
{
	struct pty *p = f->priv;

	p->master_open = false;
	p->tty.hungup = true;
	tty_hangup(&p->tty);
	wakeup(&p->tty);
	wakeup(&p->tty.column);
	if (p->slave_opens == 0)
		pty_free(p);
}

static ssize_t master_read(struct file *f, void *buf, size_t n, off_t *off)
{
	struct pty *p = f->priv;
	char *out = buf;
	size_t done = 0;
	int err;
	(void)off;

	while (!buffered(p)) {
		/* Every slave descriptor closed: end of the session. */
		if (p->slave_ever_opened && p->slave_opens == 0)
			return -EIO;
		if (f->flags & O_NONBLOCK)
			return -EAGAIN;
		if ((err = sleep_on(p, true)) != 0)
			return err;
	}
	while (done < n && buffered(p))
		out[done++] = p->buf[p->tail++ % MASTER_BUF];
	wakeup(&p->tty.column);		/* the slave may write again */
	return done;
}

static ssize_t master_write(struct file *f, const void *buf, size_t n,
    off_t *off)
{
	struct pty *p = f->priv;
	const char *s = buf;
	size_t done = 0;
	int err;
	(void)off;

	while (done < n) {
		if (p->slave_ever_opened && p->slave_opens == 0 && !done)
			return -EIO;
		if (tty_input_room(&p->tty) == 0) {
			if (done)
				break;
			if (f->flags & O_NONBLOCK)
				return -EAGAIN;
			if ((err = sleep_on(&p->tty.rhead, true)) != 0)
				return err;
			continue;
		}
		tty_input(&p->tty, s[done++]);
	}
	return done;
}

static int master_poll(struct file *f)
{
	struct pty *p = f->priv;
	int ev = 0;

	if (buffered(p))
		ev |= POLLIN;
	if (tty_input_room(&p->tty))
		ev |= POLLOUT;
	if (p->slave_ever_opened && p->slave_opens == 0)
		ev |= POLLHUP;
	return ev;
}

static int master_ioctl(struct file *f, unsigned long req, void *arg)
{
	struct pty *p = f->priv;
	int v;

	switch (req) {
	case TIOCGPTN:
		return copy_to_user(arg, &p->index, sizeof(int));
	case TIOCSPTLCK:
		if (copy_from_user(&v, arg, sizeof(v)))
			return -EFAULT;
		p->locked = v != 0;
		return 0;
	case FIONREAD:
		v = buffered(p);
		return copy_to_user(arg, &v, sizeof(v));
	default: {
		/* Terminal settings and window size act on the slave. */
		struct file tmp = *f;
		tmp.priv = &p->tty;
		return tty_ioctl(&tmp, req, arg);
	}
	}
}

static const struct file_ops master_fops = {
	.release = master_release,
	.read = master_read,
	.write = master_write,
	.poll = master_poll,
	.ioctl = master_ioctl,
};

const struct file_ops ptmx_fops = {
	.open = ptmx_open,
};

/* /dev/pts/N */

static int slave_open(struct inode *ino, struct file *f)
{
	struct pty *p = ino->priv;

	if (!p || !p->used || p->inode != ino || !p->master_open)
		return -EIO;
	if (p->locked)
		return -EIO;
	p->slave_opens++;
	p->slave_ever_opened = true;
	return tty_open(&p->tty, f);
}

static void slave_release(struct file *f)
{
	struct tty *tty = f->priv;
	struct pty *p = tty->driver;

	if (--p->slave_opens == 0) {
		wakeup(p);		/* the master reads EIO */
		if (!p->master_open)
			pty_free(p);
	}
}

static const struct file_ops slave_fops = {
	.open = slave_open,
	.release = slave_release,
	.read = tty_read,
	.write = tty_write,
	.ioctl = tty_ioctl,
	.poll = tty_poll,
};

/* The /dev/pts directory. */

struct inode *pty_lookup(const char *name, size_t len)
{
	int n = 0;

	if (len == 0 || len > 3)
		return NULL;
	for (size_t i = 0; i < len; i++) {
		if (name[i] < '0' || name[i] > '9')
			return NULL;
		n = n * 10 + name[i] - '0';
	}
	if (n >= NPTY || !ptys[n].used || !ptys[n].inode)
		return NULL;
	return iget(ptys[n].inode);
}

/* The inode of the n'th pty in use at or after slot *pos, or NULL. */
struct inode *pty_next(int *pos)
{
	for (; *pos < NPTY; (*pos)++)
		if (ptys[*pos].used && ptys[*pos].inode)
			return ptys[(*pos)++].inode;
	return NULL;
}
