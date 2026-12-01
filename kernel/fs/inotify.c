/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * inotify: reports of changes to files and directories, read from a file
 * descriptor.
 *
 * An instance (inotify_init1) is an open file with a queue of events and
 * a list of watches.  A watch names an inode and the events wanted from
 * it; it holds a reference to the inode, and the inode lists its watches
 * (struct inode .watches), so the VFS can deliver an event by walking that
 * list.  A directory's watch sees what happens to the names in it
 * (created, deleted, moved in or out); a file's watch sees what happens
 * to the file.  There are no dentries here, so unlike Linux a directory
 * watch does not also hear about writes to the files in it.
 *
 * Identical consecutive events are merged.  When the queue is full the
 * rest are dropped and one IN_Q_OVERFLOW event says so.
 */
#include <kernel.h>
#include <mm.h>
#include <proc.h>
#include <sys.h>
#include <vfs.h>

#include <abi/errno.h>
#include <abi/inotify.h>
#include <abi/fcntl.h>
#include <abi/socket.h>	/* FIONREAD */
#include <abi/poll.h>

#define QUEUE_MAX	16384		/* bytes of events */

struct inotify_watch {
	struct inotify	*in;
	struct inode	*ino;
	int		wd;
	uint32_t	mask;
	struct inotify_watch *next_on_inode;
	struct inotify_watch *next_in_instance;
};

struct inotify {
	struct inotify_watch *watches;
	int		next_wd;
	char		*queue;		/* whole events, oldest first */
	size_t		used;
	size_t		last;		/* offset of the newest event */
	bool		overflowed;
};

static uint32_t next_cookie = 1;

uint32_t inotify_cookie(void)
{
	return next_cookie++;
}

static size_t event_size(size_t namelen)
{
	/* The name, its NUL and padding to keep the next event aligned. */
	return sizeof(struct __k_inotify_event) +
	    (namelen ? ALIGN_UP(namelen + 1, 4) : 0);
}

static void queue_event(struct inotify *in, int wd, uint32_t mask,
    uint32_t cookie, const char *name, size_t len)
{
	size_t size = event_size(len);
	struct __k_inotify_event *e;

	if (in->used) {
		e = (void *)(in->queue + in->last);
		if (e->wd == wd && e->mask == mask && e->cookie == cookie &&
		    in->used - in->last == size &&
		    (len == 0 || (strncmp(e->name, name, len) == 0 &&
		    e->name[len] == '\0')))
			return;
	}
	if (in->overflowed)
		return;
	if (in->used + size + event_size(0) > QUEUE_MAX) {
		/* Room is kept for this. */
		e = (void *)(in->queue + in->used);
		memset(e, 0, sizeof(*e));
		e->wd = -1;
		e->mask = IN_Q_OVERFLOW;
		in->last = in->used;
		in->used += sizeof(*e);
		in->overflowed = true;
		wakeup(in);
		return;
	}
	e = (void *)(in->queue + in->used);
	memset(e, 0, size);
	e->wd = wd;
	e->mask = mask;
	e->cookie = cookie;
	e->len = size - sizeof(*e);
	if (len)
		memcpy(e->name, name, len);
	in->last = in->used;
	in->used += size;
	wakeup(in);
}

/* Unhook a watch from its inode and instance, and free it. */
static void watch_free(struct inotify_watch *w)
{
	struct inotify_watch **pp;

	for (pp = (struct inotify_watch **)&w->ino->watches; *pp;
	    pp = &(*pp)->next_on_inode)
		if (*pp == w) {
			*pp = w->next_on_inode;
			break;
		}
	for (pp = &w->in->watches; *pp; pp = &(*pp)->next_in_instance)
		if (*pp == w) {
			*pp = w->next_in_instance;
			break;
		}
	iput(w->ino);
	kfree(w);
}

void inotify_event(struct inode *ino, uint32_t mask, uint32_t cookie,
    const char *name, size_t len)
{
	struct inotify_watch *w, *next;

	for (w = ino->watches; w; w = next) {
		next = w->next_on_inode;
		if (!(w->mask & mask & IN_ALL_EVENTS))
			continue;
		queue_event(w->in, w->wd, mask & (IN_ALL_EVENTS | IN_ISDIR),
		    cookie, name, len);
		if (w->mask & IN_ONESHOT) {
			queue_event(w->in, w->wd, IN_IGNORED, 0, NULL, 0);
			watch_free(w);
		}
	}
}

/* The inode is gone from the file system: tell its watchers, then drop. */
void inotify_gone(struct inode *ino)
{
	struct inotify_watch *w;

	inotify_event(ino, IN_DELETE_SELF, 0, NULL, 0);
	while ((w = ino->watches)) {
		queue_event(w->in, w->wd, IN_IGNORED, 0, NULL, 0);
		watch_free(w);
	}
}

/* ------------------------------------------------------------- the file */

static ssize_t inotify_read(struct file *f, void *buf, size_t n, off_t *off)
{
	struct inotify *in = f->priv;
	size_t done = 0;
	(void)off;

	while (in->used == 0) {
		if (f->flags & O_NONBLOCK)
			return -EAGAIN;
		int err = sleep_on(in, true);
		if (err)
			return err;
	}
	/* Whole events only; a buffer too small for the first is an error. */
	while (done < in->used) {
		struct __k_inotify_event *e = (void *)(in->queue + done);
		size_t size = sizeof(*e) + e->len;
		if (done + size > n)
			break;
		done += size;
	}
	if (done == 0)
		return -EINVAL;
	memcpy(buf, in->queue, done);
	memmove(in->queue, in->queue + done, in->used - done);
	in->used -= done;
	in->last = in->used ? in->last - done : 0;
	if (in->used == 0)
		in->overflowed = false;
	return done;
}

static int inotify_poll(struct file *f)
{
	struct inotify *in = f->priv;

	return in->used ? POLLIN | POLLRDNORM : 0;
}

static int inotify_ioctl(struct file *f, unsigned long req, void *arg)
{
	struct inotify *in = f->priv;
	int n = in->used;

	if (req != FIONREAD)
		return -ENOTTY;
	return copy_to_user(arg, &n, sizeof(n));
}

static void inotify_release(struct file *f)
{
	struct inotify *in = f->priv;

	while (in->watches)
		watch_free(in->watches);
	kfree(in->queue);
	kfree(in);
}

static const struct file_ops inotify_fops = {
	.read = inotify_read,
	.poll = inotify_poll,
	.ioctl = inotify_ioctl,
	.release = inotify_release,
};

/* ---------------------------------------------------------- system calls */

long sys_inotify_init1(int flags)
{
	struct inotify *in;
	struct inode *ino;
	struct file *f;
	int fd;

	if (flags & ~(IN_CLOEXEC | IN_NONBLOCK))
		return -EINVAL;
	in = kzalloc(sizeof(*in));
	ino = inode_alloc(DEV_ANONFS, S_IFREG | 0600);
	if (!in || !ino || !(in->queue = kmalloc(QUEUE_MAX))) {
		if (in)
			kfree(in->queue);
		kfree(in);
		kfree(ino);
		return -ENOMEM;
	}
	in->next_wd = 1;
	ino->fops = &inotify_fops;
	f = file_alloc(ino, O_RDONLY | (flags & IN_NONBLOCK));
	iput(ino);
	if (!f) {
		kfree(in->queue);
		kfree(in);
		return -ENFILE;
	}
	f->priv = in;
	fd = fd_alloc(current, f, 0, (flags & IN_CLOEXEC) ? FD_CLOEXEC : 0);
	if (fd < 0)
		file_put(f);
	return fd;
}

static struct file *inotify_file(int fd, long *err)
{
	struct file *f = fd_get(fd);

	if (!f) {
		*err = -EBADF;
		return NULL;
	}
	if (f->fops != &inotify_fops) {
		*err = -EINVAL;
		return NULL;
	}
	return f;
}

long sys_inotify_add_watch(int fd, const char *upath, uint32_t mask)
{
	struct inotify_watch *w;
	struct inotify *in;
	struct inode *ino;
	struct file *f;
	char *path;
	long err;

	if (!(f = inotify_file(fd, &err)))
		return err;
	in = f->priv;
	if (!(mask & IN_ALL_EVENTS))
		return -EINVAL;
	if ((mask & (IN_MASK_ADD | IN_MASK_CREATE)) ==
	    (IN_MASK_ADD | IN_MASK_CREATE))
		return -EINVAL;
	path = user_strdup(upath, PATH_MAX);
	if (IS_ERR(path))
		return PTR_ERR(path);
	if (!*path) {
		kfree(path);
		return -ENOENT;
	}
	err = vfs_lookup(path, (mask & IN_DONT_FOLLOW) ? 0 : LOOKUP_FOLLOW,
	    &ino);
	kfree(path);
	if (err)
		return err;
	if ((mask & IN_ONLYDIR) && !S_ISDIR(ino->mode)) {
		iput(ino);
		return -ENOTDIR;
	}
	if ((err = inode_permission(ino, R_OK))) {
		iput(ino);
		return err;
	}

	for (w = in->watches; w; w = w->next_in_instance)
		if (w->ino == ino)
			break;
	if (w) {
		iput(ino);
		if (mask & IN_MASK_CREATE)
			return -EEXIST;
		w->mask = (mask & IN_MASK_ADD) ? w->mask | mask : mask;
		return w->wd;
	}
	if (!(w = kzalloc(sizeof(*w)))) {
		iput(ino);
		return -ENOMEM;
	}
	w->in = in;
	w->ino = ino;			/* the lookup's reference */
	w->wd = in->next_wd++;
	w->mask = mask;
	w->next_on_inode = ino->watches;
	ino->watches = w;
	w->next_in_instance = in->watches;
	in->watches = w;
	return w->wd;
}

long sys_inotify_rm_watch(int fd, int wd)
{
	struct inotify_watch *w;
	struct inotify *in;
	struct file *f;
	long err;

	if (!(f = inotify_file(fd, &err)))
		return err;
	in = f->priv;
	for (w = in->watches; w; w = w->next_in_instance)
		if (w->wd == wd)
			break;
	if (!w)
		return -EINVAL;
	queue_event(in, wd, IN_IGNORED, 0, NULL, 0);
	watch_free(w);
	return 0;
}
