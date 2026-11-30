/* SPDX-License-Identifier: BSD-2-Clause */
/* Open file descriptions and per-process descriptor tables. */
#include <proc.h>
#include <vfs.h>

struct file *file_alloc(struct inode *ino, int flags)
{
	struct file *f = kzalloc(sizeof(*f));

	if (!f)
		return NULL;
	f->refcount = 1;
	f->flags = flags;
	f->inode = iget(ino);
	f->fops = ino->fops;
	return f;
}

struct file *file_get(struct file *f)
{
	f->refcount++;
	return f;
}

void file_put(struct file *f)
{
	if (!f)
		return;
	assert(f->refcount > 0);
	if (--f->refcount)
		return;
	if (f->fops && f->fops->release)
		f->fops->release(f);
	iput(f->inode);
	kfree(f);
}

static bool readable(const struct file *f)
{
	int acc = f->flags & O_ACCMODE;
	return acc == O_RDONLY || acc == O_RDWR;
}

static bool writable(const struct file *f)
{
	int acc = f->flags & O_ACCMODE;
	return acc == O_WRONLY || acc == O_RDWR;
}

static ssize_t do_read(struct file *f, void *buf, size_t n, off_t *off)
{
	if (!readable(f))
		return -EBADF;
	if (S_ISDIR(f->inode->mode))
		return -EISDIR;
	if (!f->fops || !f->fops->read)
		return -EINVAL;

	ssize_t ret = f->fops->read(f, buf, n, off);
	if (ret > 0 && S_ISREG(f->inode->mode))
		inode_touch(f->inode, true, false, false);
	return ret;
}

ssize_t file_read(struct file *f, void *buf, size_t n)
{
	off_t off = f->offset;
	ssize_t ret = do_read(f, buf, n, &off);

	if (ret >= 0)
		f->offset = off;
	return ret;
}

static bool seekable(struct file *f)
{
	return !S_ISFIFO(f->inode->mode) && !S_ISSOCK(f->inode->mode);
}

/* pread(): read at off without moving the file offset. */
ssize_t file_pread(struct file *f, void *buf, size_t n, off_t off)
{
	if (!seekable(f))
		return -ESPIPE;
	if (off < 0)
		return -EINVAL;
	return do_read(f, buf, n, &off);
}

static ssize_t do_write(struct file *f, const void *buf, size_t n,
    off_t *off)
{
	if (!writable(f))
		return -EBADF;
	if (!f->fops || !f->fops->write)
		return -EINVAL;

	/* RLIMIT_FSIZE; the kernel's own writes (at boot) have no limit. */
	if (current && S_ISREG(f->inode->mode)) {
		uint64_t limit = rlimit_cur(current, RLIMIT_FSIZE);
		if ((uint64_t)*off >= limit && n > 0) {
			signal_send(current, SIGXFSZ);
			return -EFBIG;
		}
		if ((uint64_t)*off + n > limit)
			n = limit - *off;
	}
	return f->fops->write(f, buf, n, off);
}

ssize_t file_write(struct file *f, const void *buf, size_t n)
{
	if ((f->flags & O_APPEND) && S_ISREG(f->inode->mode))
		f->offset = f->inode->size;
	off_t off = f->offset;
	ssize_t ret = do_write(f, buf, n, &off);

	if (ret >= 0)
		f->offset = off;
	return ret;
}

/* pwrite(): write at off, even with O_APPEND, leaving the offset alone. */
ssize_t file_pwrite(struct file *f, const void *buf, size_t n, off_t off)
{
	if (!seekable(f))
		return -ESPIPE;
	if (off < 0)
		return -EINVAL;
	return do_write(f, buf, n, &off);
}

/* Read from an inode with a kernel buffer, e.g. for exec(). */
ssize_t kernel_read(struct inode *ino, void *buf, size_t n, off_t off)
{
	struct file f = {
		.refcount = 1, .flags = O_RDONLY, .inode = ino,
		.fops = ino->fops,
	};

	if (!f.fops || !f.fops->read)
		return -EINVAL;
	return f.fops->read(&f, buf, n, &off);
}

int fd_alloc(struct proc *p, struct file *f, int min, int fdflags)
{
	int limit = MIN(rlimit_cur(p, RLIMIT_NOFILE), (uint64_t)OPEN_MAX);

	for (int fd = min; fd < limit; fd++) {
		if (!p->files[fd]) {
			p->files[fd] = f;
			p->fd_flags[fd] = fdflags;
			return fd;
		}
	}
	return -EMFILE;
}

struct file *fd_get(int fd)
{
	if (fd < 0 || fd >= OPEN_MAX)
		return NULL;
	return current->files[fd];
}

int fd_close(struct proc *p, int fd)
{
	struct file *f;

	if (fd < 0 || fd >= OPEN_MAX || !(f = p->files[fd]))
		return -EBADF;
	p->files[fd] = NULL;
	p->fd_flags[fd] = 0;
	/* Closing any descriptor for a file drops the process's locks on it. */
	if (f->inode->locks)
		lock_release(f->inode, p->pid);
	file_put(f);
	return 0;
}

void fd_close_all(struct proc *p)
{
	for (int fd = 0; fd < OPEN_MAX; fd++)
		if (p->files[fd])
			fd_close(p, fd);
}

void fd_close_on_exec(struct proc *p)
{
	for (int fd = 0; fd < OPEN_MAX; fd++)
		if (p->files[fd] && (p->fd_flags[fd] & FD_CLOEXEC))
			fd_close(p, fd);
}
