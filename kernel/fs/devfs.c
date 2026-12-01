/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * devfs: a flat, read-only directory of character devices, mounted on
 * /dev.  Device nodes created with mknod() elsewhere resolve their file
 * operations through chrdev_fops() as well.
 */
#include <proc.h>
#include <tty.h>
#include <vfs.h>

#include <abi/fb.h>

struct chrdev {
	const char		*name;
	dev_t			rdev;
	mode_t			mode;
	const struct file_ops	*fops;
	struct inode		*inode;
};

/* Memory devices */

static ssize_t null_read(struct file *f, void *buf, size_t n, off_t *off)
{
	(void)f, (void)buf, (void)n, (void)off;
	return 0;
}

static ssize_t null_write(struct file *f, const void *buf, size_t n,
    off_t *off)
{
	(void)f, (void)buf, (void)off;
	return n;
}

static ssize_t zero_read(struct file *f, void *buf, size_t n, off_t *off)
{
	(void)f, (void)off;
	memset(buf, 0, n);
	return n;
}

static ssize_t full_write(struct file *f, const void *buf, size_t n,
    off_t *off)
{
	(void)f, (void)buf, (void)n, (void)off;
	return -ENOSPC;
}

/*
 * Not cryptographically secure: xorshift64* stirred with the cycle
 * counter on every read.
 */
static uint64_t rng_state = 0x9e3779b97f4a7c15ull;

void random_bytes(void *buf, size_t n)
{
	uint32_t lo, hi;

	__asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi));
	rng_state ^= ((uint64_t)hi << 32 | lo) + ticks;
	for (size_t i = 0; i < n; i++) {
		rng_state ^= rng_state >> 12;
		rng_state ^= rng_state << 25;
		rng_state ^= rng_state >> 27;
		((uint8_t *)buf)[i] = (rng_state * 0x2545f4914f6cdd1dull) >> 56;
	}
}

static ssize_t random_read(struct file *f, void *buf, size_t n, off_t *off)
{
	(void)f, (void)off;
	random_bytes(buf, n);
	return n;
}

static const struct file_ops null_fops = {
	.read = null_read, .write = null_write,
};
static const struct file_ops zero_fops = {
	.read = zero_read, .write = null_write,
};
static const struct file_ops full_fops = {
	.read = zero_read, .write = full_write,
};
static const struct file_ops random_fops = {
	.read = random_read, .write = null_write,
};

/* Terminals */

static int console_open(struct inode *ino, struct file *f)
{
	(void)ino;
	return tty_open(&console_tty, f);
}

/* /dev/tty is whatever the opener's controlling terminal is. */
static int devtty_open(struct inode *ino, struct file *f)
{
	(void)ino;
	if (!current || !current->ctty)
		return -ENXIO;
	f->flags |= O_NOCTTY;
	return tty_open(current->ctty, f);
}

/*
 * The open file that put the console into graphics mode.  When it is
 * closed for the last time (the X server exits or crashes), the console
 * goes back to text.
 */
static struct file *graphics_owner;

static int console_ioctl(struct file *f, unsigned long req, void *arg)
{
	int mode, err;

	switch (req) {
	case KDGETMODE:
		mode = vga_graphics() ? KD_GRAPHICS : KD_TEXT;
		return copy_to_user(arg, &mode, sizeof(mode));
	case KDSETMODE:
		/* Takes its argument by value, as on other systems. */
		mode = (int)(uintptr_t)arg;
		if (mode != KD_TEXT && mode != KD_GRAPHICS)
			return -EINVAL;
		if ((err = vga_set_graphics(mode == KD_GRAPHICS)) != 0)
			return err;
		graphics_owner = mode == KD_GRAPHICS ? f : NULL;
		return 0;
	default:
		return tty_ioctl(f, req, arg);
	}
}

static void console_release(struct file *f)
{
	if (f == graphics_owner) {
		vga_set_graphics(false);
		graphics_owner = NULL;
	}
}

static const struct file_ops console_fops = {
	.open = console_open, .release = console_release, .read = tty_read,
	.write = tty_write, .ioctl = console_ioctl, .poll = tty_poll,
};
static const struct file_ops devtty_fops = {
	.open = devtty_open, .read = tty_read, .write = tty_write,
	.ioctl = tty_ioctl, .poll = tty_poll,
};

static struct chrdev devices[] = {
	{ "null",    MKDEV(1, 3), 0666, &null_fops,    NULL },
	{ "zero",    MKDEV(1, 5), 0666, &zero_fops,    NULL },
	{ "full",    MKDEV(1, 7), 0666, &full_fops,    NULL },
	{ "random",  MKDEV(1, 8), 0444, &random_fops,  NULL },
	{ "urandom", MKDEV(1, 9), 0444, &random_fops,  NULL },
	{ "tty",     MKDEV(5, 0), 0666, &devtty_fops,  NULL },
	{ "console", MKDEV(5, 1), 0620, &console_fops, NULL },
	{ "ptmx",    MKDEV(5, 2), 0666, &ptmx_fops,    NULL },
	{ "fb0",     MKDEV(29, 0), 0660, &fb_fops,     NULL },
	{ "kbd",     MKDEV(10, 1), 0600, &kbd_fops,    NULL },
	{ "mouse",   MKDEV(10, 2), 0660, &mouse_fops,  NULL },
};

/* Nodes drivers add as they find devices (disks and partitions). */
struct devnode {
	char		name[16];
	struct inode	*inode;
	struct devnode	*next;
};
static struct devnode *dynamic;

static struct inode *devfs_root;
/* Symbolic links into /proc/self/fd. */
static const struct {
	const char	*name;
	const char	*target;
} links[] = {
	{ "fd",     "/proc/self/fd" },
	{ "stdin",  "/proc/self/fd/0" },
	{ "stdout", "/proc/self/fd/1" },
	{ "stderr", "/proc/self/fd/2" },
};
static struct inode *link_inodes[4];
static struct inode *pts_dir;	/* /dev/pts: pty slaves */
static struct inode *shm_dir;	/* /dev/shm: a tmpfs is mounted here */

static ssize_t fd_link_readlink(struct inode *ino, char *buf, size_t len)
{
	const char *target = links[(uintptr_t)ino->priv].target;
	size_t n = MIN(len, strlen(target));

	memcpy(buf, target, n);
	return n;
}

static const struct inode_ops fd_link_iops = {
	.readlink = fd_link_readlink,
};

const struct file_ops *chrdev_fops(dev_t rdev)
{
	for (size_t i = 0; i < ARRAY_SIZE(devices); i++)
		if (devices[i].rdev == rdev)
			return devices[i].fops;
	return NULL;
}

extern const struct file_ops blk_fops;

/* The operations for a block device node made with mknod(). */
const struct file_ops *blkdev_fops(dev_t rdev)
{
	return MAJOR(rdev) == 8 ? &blk_fops : NULL;
}

void devfs_add(const char *name, mode_t mode, dev_t rdev,
    const struct file_ops *fops, void *priv)
{
	struct devnode *n = kzalloc(sizeof(*n)), **pp;

	if (!n || !(n->inode = inode_alloc(DEV_DEVFS, mode))) {
		kfree(n);
		return;
	}
	strlcpy(n->name, name, sizeof(n->name));
	n->inode->rdev = rdev;
	n->inode->fops = fops;
	n->inode->priv = priv;
	n->inode->nlink = 1;
	for (pp = &dynamic; *pp; pp = &(*pp)->next)
		;
	*pp = n;
}

void devfs_remove(const char *name)
{
	for (struct devnode **pp = &dynamic, *n; (n = *pp); pp = &n->next) {
		if (strcmp(n->name, name) != 0)
			continue;
		*pp = n->next;
		/* Whoever still holds the inode finds no device behind it. */
		n->inode->priv = NULL;
		n->inode->nlink = 0;
		iput(n->inode);
		kfree(n);
		return;
	}
}

static int devfs_lookup(struct inode *dir, const char *name, size_t len,
    struct inode **out)
{
	if (len == 2 && name[0] == '.' && name[1] == '.') {
		/* From the root, only reached for an unmounted devfs. */
		*out = iget(dir == devfs_root ? dir : devfs_root);
		return 0;
	}
	if (dir == pts_dir) {
		struct inode *ino = pty_lookup(name, len);
		if (!ino)
			return -ENOENT;
		*out = ino;
		return 0;
	}
	for (size_t i = 0; i < ARRAY_SIZE(links); i++) {
		if (strlen(links[i].name) == len &&
		    memcmp(links[i].name, name, len) == 0) {
			*out = iget(link_inodes[i]);
			return 0;
		}
	}
	if (len == 3 && memcmp(name, "pts", 3) == 0) {
		*out = iget(pts_dir);
		return 0;
	}
	if (len == 3 && memcmp(name, "shm", 3) == 0) {
		*out = iget(shm_dir);
		return 0;
	}
	for (size_t i = 0; i < ARRAY_SIZE(devices); i++) {
		if (strlen(devices[i].name) == len &&
		    memcmp(devices[i].name, name, len) == 0) {
			*out = iget(devices[i].inode);
			return 0;
		}
	}
	for (struct devnode *n = dynamic; n; n = n->next) {
		if (strlen(n->name) == len && memcmp(n->name, name, len) == 0) {
			*out = iget(n->inode);
			return 0;
		}
	}
	return -ENOENT;
}

static ssize_t devfs_readdir(struct file *f, void *buf, size_t len)
{
	size_t used = 0;
	off_t pos = f->offset;

	for (;; pos++) {
		const char *name;
		ino_t ino;
		unsigned char type = DT_CHR;

		char num[8];
		if (f->inode == pts_dir) {
			if (pos == 0 || pos == 1) {
				name = pos ? ".." : ".";
				ino = pos ? devfs_root->ino : pts_dir->ino;
				type = DT_DIR;
			} else {
				int slot = pos - 2;
				struct inode *pi = pty_next(&slot);
				if (!pi)
					break;
				snprintf(num, sizeof(num), "%u",
				    (unsigned)(pi->rdev & 0xff));
				name = num;
				ino = pi->ino;
				pos = slot + 1;		/* resume after this slot */
			}
		} else if (pos == 0) {
			name = ".";
			ino = devfs_root->ino;
			type = DT_DIR;
		} else if (pos == 1) {
			name = "..";
			ino = devfs_root->covered ? devfs_root->covered->ino :
			    devfs_root->ino;
			type = DT_DIR;
		} else if ((size_t)(pos - 2) < ARRAY_SIZE(devices)) {
			name = devices[pos - 2].name;
			ino = devices[pos - 2].inode->ino;
		} else if ((size_t)(pos - 2) < ARRAY_SIZE(devices) +
		    ARRAY_SIZE(links)) {
			size_t i = pos - 2 - ARRAY_SIZE(devices);
			name = links[i].name;
			ino = link_inodes[i]->ino;
			type = DT_LNK;
		} else if ((size_t)(pos - 2) == ARRAY_SIZE(devices) +
		    ARRAY_SIZE(links)) {
			name = "pts";
			ino = pts_dir->ino;
			type = DT_DIR;
		} else if ((size_t)(pos - 2) == ARRAY_SIZE(devices) +
		    ARRAY_SIZE(links) + 1) {
			name = "shm";
			ino = shm_dir->ino;
			type = DT_DIR;
		} else {
			size_t i = pos - 2 - ARRAY_SIZE(devices) -
			    ARRAY_SIZE(links) - 2;
			struct devnode *n = dynamic;
			while (n && i--)
				n = n->next;
			if (!n)
				break;
			name = n->name;
			ino = n->inode->ino;
			type = S_ISBLK(n->inode->mode) ? DT_BLK : DT_CHR;
		}

		size_t namelen = strlen(name);
		size_t reclen = ALIGN_UP(sizeof(struct __k_dirent) + namelen + 1,
		    4);
		if (used + reclen > len)
			break;
		struct __k_dirent *d = (void *)((char *)buf + used);
		d->d_ino = ino;
		d->d_off = pos + 1;
		d->d_reclen = reclen;
		d->d_type = type;
		memcpy(d->d_name, name, namelen + 1);
		used += reclen;
	}
	f->offset = pos;
	return used;
}

static const struct inode_ops devfs_dir_iops = {
	.lookup = devfs_lookup,
};

static const struct file_ops devfs_dir_fops = {
	.readdir = devfs_readdir,
};

struct inode *devfs_create_root(void)
{
	devfs_root = inode_alloc(DEV_DEVFS, S_IFDIR | 0755);
	if (!devfs_root)
		panic("devfs: out of memory");
	devfs_root->nlink = 2;
	devfs_root->iops = &devfs_dir_iops;
	devfs_root->fops = &devfs_dir_fops;

	pts_dir = inode_alloc(DEV_DEVFS, S_IFDIR | 0755);
	shm_dir = inode_alloc(DEV_DEVFS, S_IFDIR | 01777);
	if (!pts_dir || !shm_dir)
		panic("devfs: out of memory");
	pts_dir->nlink = shm_dir->nlink = 2;
	pts_dir->iops = shm_dir->iops = &devfs_dir_iops;
	pts_dir->fops = shm_dir->fops = &devfs_dir_fops;

	for (size_t i = 0; i < ARRAY_SIZE(links); i++) {
		struct inode *l = inode_alloc(DEV_DEVFS, S_IFLNK | 0777);
		if (!l)
			panic("devfs: out of memory");
		l->nlink = 1;
		l->size = strlen(links[i].target);
		l->iops = &fd_link_iops;
		l->priv = (void *)(uintptr_t)i;
		link_inodes[i] = l;
	}

	for (size_t i = 0; i < ARRAY_SIZE(devices); i++) {
		struct inode *ino = inode_alloc(DEV_DEVFS,
		    S_IFCHR | devices[i].mode);
		if (!ino)
			panic("devfs: out of memory");
		ino->nlink = 1;
		ino->rdev = devices[i].rdev;
		ino->fops = devices[i].fops;
		devices[i].inode = ino;
	}
	return devfs_root;
}
