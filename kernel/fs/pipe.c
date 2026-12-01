/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * Pipes and FIFOs.  Both are a bounded byte queue with reader and writer
 * counts; an anonymous pipe gets a private inode, a FIFO borrows the
 * inode of its directory entry and creates the queue on first open.
 */
#include <proc.h>
#include <vfs.h>

#include <abi/poll.h>
#include <abi/socket.h>

#define PIPE_SIZE	8192
#define PIPE_BUF	4096	/* writes up to this size are atomic */

struct pipe {
	char		buf[PIPE_SIZE];
	unsigned	head;		/* next byte to read */
	unsigned	count;
	unsigned	readers;
	unsigned	writers;
	/*
	 * Bumped on every open for reading/writing, so that a FIFO opener
	 * waiting for a peer notices one that came and went while it slept.
	 */
	unsigned	read_opens;
	unsigned	write_opens;
};

static const struct file_ops pipe_fops;
static const struct file_ops fifo_fops;

static bool f_readable(const struct file *f)
{
	return (f->flags & O_ACCMODE) != O_WRONLY;
}

static bool f_writable(const struct file *f)
{
	return (f->flags & O_ACCMODE) != O_RDONLY;
}

int pipe_create(struct file **rd, struct file **wr)
{
	struct inode *ino = inode_alloc(DEV_PIPEFS, S_IFIFO | 0600);
	struct pipe *p = kzalloc(sizeof(*p));

	if (!ino || !p)
		goto nomem;
	ino->fops = &pipe_fops;
	ino->pipe = p;

	*rd = file_alloc(ino, O_RDONLY);
	*wr = file_alloc(ino, O_WRONLY);
	if (!*rd || !*wr) {
		kfree(*rd);
		kfree(*wr);
		goto nomem;
	}
	(*rd)->priv = (*wr)->priv = p;
	p->readers = p->writers = 1;
	iput(ino);
	return 0;

nomem:
	kfree(p);
	kfree(ino);
	return -ENFILE;
}

static ssize_t pipe_read(struct file *f, void *buf, size_t n, off_t *off)
{
	struct pipe *p = f->priv;
	(void)off;

	if (n == 0)
		return 0;
	while (p->count == 0) {
		if (p->writers == 0)
			return 0;
		if (f->flags & O_NONBLOCK)
			return -EAGAIN;
		int err = sleep_on(p, true);
		if (err)
			return err;
	}

	size_t done = 0;
	while (done < n && p->count) {
		size_t chunk = MIN(n - done, p->count);
		chunk = MIN(chunk, PIPE_SIZE - p->head);
		memcpy((char *)buf + done, p->buf + p->head, chunk);
		p->head = (p->head + chunk) % PIPE_SIZE;
		p->count -= chunk;
		done += chunk;
	}
	wakeup(p);
	return done;
}

static ssize_t pipe_write(struct file *f, const void *buf, size_t n,
    off_t *off)
{
	struct pipe *p = f->priv;
	size_t done = 0;
	(void)off;

	while (done < n) {
		if (p->readers == 0) {
			signal_send(current, SIGPIPE);
			return done ? (ssize_t)done : -EPIPE;
		}

		size_t space = PIPE_SIZE - p->count;
		/* Small writes go in whole or not at all. */
		size_t need = n <= PIPE_BUF ? n - done : 1;
		if (space < need) {
			if (f->flags & O_NONBLOCK)
				return done ? (ssize_t)done : -EAGAIN;
			int err = sleep_on(p, true);
			if (err)
				return done ? (ssize_t)done : err;
			continue;
		}

		while (done < n && p->count < PIPE_SIZE) {
			unsigned tail = (p->head + p->count) % PIPE_SIZE;
			size_t chunk = MIN(n - done, PIPE_SIZE - p->count);
			chunk = MIN(chunk, PIPE_SIZE - tail);
			memcpy(p->buf + tail, (const char *)buf + done, chunk);
			p->count += chunk;
			done += chunk;
		}
		wakeup(p);
	}
	return done;
}

static int pipe_poll(struct file *f)
{
	struct pipe *p = f->priv;
	int mask = 0;

	if (f_readable(f)) {
		if (p->count)
			mask |= POLLIN;
		if (p->writers == 0)
			mask |= POLLHUP;
	}
	if (f_writable(f)) {
		if (p->readers == 0)
			mask |= POLLERR;
		else if (PIPE_SIZE - p->count >= PIPE_BUF)
			mask |= POLLOUT;
	}
	return mask;
}

static void pipe_release(struct file *f)
{
	struct pipe *p = f->priv;
	struct inode *ino = f->inode;

	if (f_readable(f))
		p->readers--;
	if (f_writable(f))
		p->writers--;
	wakeup(p);
	if (p->readers == 0 && p->writers == 0) {
		ino->pipe = NULL;
		kfree(p);
	}
}

/*
 * Opening a FIFO for reading blocks until there is a writer and vice
 * versa, unless O_NONBLOCK is given: then a reader proceeds at once and
 * a writer fails with ENXIO.
 */
static int fifo_open(struct inode *ino, struct file *f)
{
	struct pipe *p = ino->pipe;

	if (!p) {
		p = kzalloc(sizeof(*p));
		if (!p)
			return -ENOMEM;
		ino->pipe = p;
	}
	f->priv = p;

	if (f_readable(f)) {
		p->readers++;
		p->read_opens++;
	}
	if (f_writable(f)) {
		p->writers++;
		p->write_opens++;
	}
	wakeup(p);

	int acc = f->flags & O_ACCMODE;
	unsigned seen_r = p->read_opens, seen_w = p->write_opens;
	int err = 0;

	if (acc == O_RDONLY && !(f->flags & O_NONBLOCK)) {
		while (p->writers == 0 && p->write_opens == seen_w &&
		    (err = sleep_on(p, true)) == 0)
			;
	} else if (acc == O_WRONLY) {
		if (p->readers == 0 && (f->flags & O_NONBLOCK))
			err = -ENXIO;
		while (!err && p->readers == 0 && p->read_opens == seen_r &&
		    (err = sleep_on(p, true)) == 0)
			;
	}
	if (err)
		pipe_release(f);
	return err;
}

static int pipe_ioctl(struct file *f, unsigned long req, void *arg)
{
	struct pipe *p = f->priv;

	if (req != FIONREAD)
		return -ENOTTY;
	int n = p ? (int)p->count : 0;
	return copy_to_user(arg, &n, sizeof(n));
}

static const struct file_ops pipe_fops = {
	.ioctl = pipe_ioctl,
	.read = pipe_read,
	.write = pipe_write,
	.release = pipe_release,
	.poll = pipe_poll,
};

static const struct file_ops fifo_fops = {
	.ioctl = pipe_ioctl,
	.open = fifo_open,
	.read = pipe_read,
	.write = pipe_write,
	.release = pipe_release,
	.poll = pipe_poll,
};

const struct file_ops *pipe_fifo_fops(void)
{
	return &fifo_fops;
}
