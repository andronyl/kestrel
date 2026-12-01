/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * tmpfs: a file system that lives entirely in kernel memory.  It serves
 * as the root file system, populated at boot from the initrd.
 *
 * Regular file data lives in page frames, found through a table indexed by
 * page number, so that mmap() can map a file's own pages.  A zero entry is
 * a hole, which reads as zeros.  Directories are singly-linked lists of
 * entries kept in creation order.
 */
#include <proc.h>
#include <vfs.h>

struct tmpfs_dirent {
	struct tmpfs_dirent	*next;
	struct inode		*inode;
	size_t			namelen;
	char			name[];
};

struct tmpfs_node {
	union {
		struct {
			uintptr_t *pages;	/* physical address of each page */
			size_t	npages;		/* length of the table */
		} file;
		struct {
			struct tmpfs_dirent *entries;
			struct inode	*parent;
		} dir;
		char	*symlink;
	};
};

static const struct inode_ops tmpfs_dir_iops;
static const struct inode_ops tmpfs_file_iops;
static const struct file_ops tmpfs_dir_fops;
static const struct file_ops tmpfs_file_fops;

static size_t inode_count;
static size_t page_count;	/* frames holding file data */

size_t tmpfs_inode_count(void)
{
	return inode_count;
}

size_t tmpfs_page_count(void)
{
	return page_count;
}

static inline struct tmpfs_node *node(struct inode *ino)
{
	return ino->priv;
}

static struct tmpfs_dirent *find(struct inode *dir, const char *name,
    size_t len, struct tmpfs_dirent ***link)
{
	struct tmpfs_dirent **pp = &node(dir)->dir.entries;

	for (; *pp; pp = &(*pp)->next) {
		if ((*pp)->namelen == len && memcmp((*pp)->name, name, len) == 0) {
			if (link)
				*link = pp;
			return *pp;
		}
	}
	return NULL;
}

static int add_entry(struct inode *dir, const char *name, size_t len,
    struct inode *ino)
{
	struct tmpfs_dirent *d = kmalloc(sizeof(*d) + len + 1);
	struct tmpfs_dirent **pp = &node(dir)->dir.entries;

	if (!d)
		return -ENOSPC;
	d->next = NULL;
	d->inode = ino;
	d->namelen = len;
	memcpy(d->name, name, len);
	d->name[len] = '\0';
	while (*pp)
		pp = &(*pp)->next;
	*pp = d;
	dir->size++;
	return 0;
}

static void remove_entry(struct inode *dir, struct tmpfs_dirent **link)
{
	struct tmpfs_dirent *d = *link;

	*link = d->next;
	kfree(d);
	dir->size--;
}

static struct inode *tmpfs_new_inode(mode_t mode, dev_t rdev)
{
	struct inode *ino = inode_alloc(DEV_TMPFS, mode);
	if (!ino)
		return NULL;

	ino->priv = kzalloc(sizeof(struct tmpfs_node));
	if (!ino->priv) {
		kfree(ino);
		return NULL;
	}
	inode_count++;

	switch (mode & S_IFMT) {
	case S_IFDIR:
		ino->iops = &tmpfs_dir_iops;
		ino->fops = &tmpfs_dir_fops;
		break;
	case S_IFREG:
		ino->iops = &tmpfs_file_iops;
		ino->fops = &tmpfs_file_fops;
		break;
	case S_IFCHR:
		ino->iops = &tmpfs_file_iops;
		ino->fops = chrdev_fops(rdev);
		ino->rdev = rdev;
		break;
	case S_IFBLK:
		ino->iops = &tmpfs_file_iops;
		ino->fops = blkdev_fops(rdev);
		ino->rdev = rdev;
		break;
	case S_IFIFO:
		ino->iops = &tmpfs_file_iops;
		ino->fops = pipe_fifo_fops();
		break;
	default:
		ino->iops = &tmpfs_file_iops;
		break;
	}
	return ino;
}

struct inode *tmpfs_create_root(void)
{
	struct inode *root = tmpfs_new_inode(S_IFDIR | 0755, 0);

	if (!root)
		return NULL;
	root->nlink = 2;
	node(root)->dir.parent = root;
	return root;
}

static int tmpfs_lookup(struct inode *dir, const char *name, size_t len,
    struct inode **out)
{
	struct tmpfs_dirent *d;

	if (len == 2 && name[0] == '.' && name[1] == '.') {
		*out = iget(node(dir)->dir.parent);
		return 0;
	}
	d = find(dir, name, len, NULL);
	if (!d)
		return -ENOENT;
	*out = iget(d->inode);
	return 0;
}

static int tmpfs_create(struct inode *dir, const char *name, size_t len,
    mode_t mode, dev_t rdev, struct inode **out)
{
	struct inode *ino;
	int err;

	if (find(dir, name, len, NULL))
		return -EEXIST;
	ino = tmpfs_new_inode(mode, rdev);
	if (!ino)
		return -ENOSPC;
	if (S_ISDIR(mode)) {
		node(ino)->dir.parent = dir;
		ino->nlink = 2;
	} else {
		ino->nlink = 1;
	}
	/* Inherit the group of a setgid directory (BSD semantics). */
	if (dir->mode & S_ISGID) {
		ino->gid = dir->gid;
		if (S_ISDIR(mode))
			ino->mode |= S_ISGID;
	}

	err = add_entry(dir, name, len, ino);
	if (err) {
		ino->nlink = 0;
		iput(ino);
		return err;
	}
	if (S_ISDIR(mode))
		dir->nlink++;
	*out = ino;
	return 0;
}

static int tmpfs_link(struct inode *dir, const char *name, size_t len,
    struct inode *target)
{
	int err;

	if (find(dir, name, len, NULL))
		return -EEXIST;
	err = add_entry(dir, name, len, target);
	if (!err)
		target->nlink++;
	return err;
}

static int tmpfs_unlink(struct inode *dir, const char *name, size_t len)
{
	struct tmpfs_dirent **link;
	struct tmpfs_dirent *d = find(dir, name, len, &link);
	struct inode *ino;

	if (!d)
		return -ENOENT;
	ino = d->inode;
	if (S_ISDIR(ino->mode))
		return -EISDIR;
	remove_entry(dir, link);
	ino->nlink--;
	inode_touch(ino, false, false, true);
	inode_unlinked(ino);
	return 0;
}

static void drop_dir(struct inode *parent, struct inode *dir)
{
	dir->nlink = 0;
	parent->nlink--;
	inode_unlinked(dir);
}

static int tmpfs_rmdir(struct inode *dir, const char *name, size_t len)
{
	struct tmpfs_dirent **link;
	struct tmpfs_dirent *d = find(dir, name, len, &link);
	struct inode *ino;

	if (!d)
		return -ENOENT;
	ino = d->inode;
	if (!S_ISDIR(ino->mode))
		return -ENOTDIR;
	if (node(ino)->dir.entries)
		return -ENOTEMPTY;
	remove_entry(dir, link);
	drop_dir(dir, ino);
	return 0;
}

/* Is dir equal to or below ancestor? */
static bool is_within(struct inode *dir, struct inode *ancestor)
{
	for (;;) {
		if (dir == ancestor)
			return true;
		struct inode *parent = node(dir)->dir.parent;
		if (parent == dir)
			return false;
		dir = parent;
	}
}

static int tmpfs_rename(struct inode *odir, const char *oname, size_t olen,
    struct inode *ndir, const char *nname, size_t nlen)
{
	struct tmpfs_dirent **olink, **nlink;
	struct tmpfs_dirent *src = find(odir, oname, olen, &olink);
	struct tmpfs_dirent *dst;
	struct inode *ino;

	if (!src)
		return -ENOENT;
	ino = src->inode;
	if (S_ISDIR(ino->mode) && is_within(ndir, ino))
		return -EINVAL;

	dst = find(ndir, nname, nlen, &nlink);
	if (dst) {
		struct inode *victim = dst->inode;
		if (victim == ino)
			return 0;
		if (S_ISDIR(ino->mode)) {
			if (!S_ISDIR(victim->mode))
				return -ENOTDIR;
			if (node(victim)->dir.entries)
				return -ENOTEMPTY;
			if (victim->mounted)
				return -EBUSY;
		} else if (S_ISDIR(victim->mode)) {
			return -EISDIR;
		}
		/* Reuse the victim's entry for the renamed inode. */
		dst->inode = ino;
		if (S_ISDIR(victim->mode))
			drop_dir(ndir, victim);
		else {
			victim->nlink--;
			inode_unlinked(victim);
		}
	} else {
		int err = add_entry(ndir, nname, nlen, ino);
		if (err)
			return err;
	}

	remove_entry(odir, olink);

	if (S_ISDIR(ino->mode) && odir != ndir) {
		node(ino)->dir.parent = ndir;
		odir->nlink--;
		ndir->nlink++;
	}
	inode_touch(ino, false, false, true);
	return 0;
}

static int tmpfs_symlink(struct inode *dir, const char *name, size_t len,
    const char *target)
{
	struct inode *ino;
	size_t tlen = strlen(target);
	char *copy = kmalloc(tlen + 1);
	int err;

	if (!copy)
		return -ENOSPC;
	memcpy(copy, target, tlen + 1);
	err = tmpfs_create(dir, name, len, S_IFLNK | 0777, 0, &ino);
	if (err) {
		kfree(copy);
		return err;
	}
	node(ino)->symlink = copy;
	ino->size = tlen;
	iput(ino);
	return 0;
}

static ssize_t tmpfs_readlink(struct inode *ino, char *buf, size_t len)
{
	size_t n;

	if (!S_ISLNK(ino->mode))
		return -EINVAL;
	n = MIN(len, (size_t)ino->size);
	memcpy(buf, node(ino)->symlink, n);
	return n;
}

static size_t pages_for(off_t size)
{
	return ALIGN_UP((uint64_t)size, PAGE_SIZE) / PAGE_SIZE;
}

/* Make the page table hold at least n entries. */
static int grow_table(struct tmpfs_node *n, size_t want)
{
	if (want <= n->file.npages)
		return 0;
	size_t cap = MAX(want, n->file.npages * 2);
	uintptr_t *t = krealloc(n->file.pages, cap * sizeof(*t));
	if (!t)
		return -ENOSPC;
	memset(t + n->file.npages, 0, (cap - n->file.npages) * sizeof(*t));
	n->file.pages = t;
	n->file.npages = cap;
	return 0;
}

/* The frame holding page idx, allocating a zeroed one for a hole. */
static int page_for_write(struct tmpfs_node *n, size_t idx, uintptr_t *pa)
{
	int err = grow_table(n, idx + 1);

	if (err)
		return err;
	if (!n->file.pages[idx]) {
		uintptr_t p = pmm_alloc();
		if (!p)
			return -ENOSPC;
		memset(P2V(p), 0, PAGE_SIZE);
		n->file.pages[idx] = p;
		page_count++;
	}
	*pa = n->file.pages[idx];
	return 0;
}

static uintptr_t page_at(struct tmpfs_node *n, size_t idx)
{
	return idx < n->file.npages ? n->file.pages[idx] : 0;
}

static int tmpfs_truncate(struct inode *ino, off_t len)
{
	struct tmpfs_node *n = node(ino);

	if (!S_ISREG(ino->mode))
		return -EINVAL;
	if (len < 0 || len > 0x7fffffff)
		return -EINVAL;
	if (len < ino->size) {
		/*
		 * Drop whole pages past the end, and zero the tail of the
		 * last one so that growing the file again exposes zeros.
		 * A page that is still mapped somewhere lives on, detached
		 * from the file.
		 */
		for (size_t i = pages_for(len); i < n->file.npages; i++) {
			if (n->file.pages[i]) {
				pmm_free(n->file.pages[i]);
				page_count--;
			}
			n->file.pages[i] = 0;
		}
		uintptr_t last = len % PAGE_SIZE ? page_at(n, len / PAGE_SIZE) : 0;
		if (last)
			memset((char *)P2V(last) + len % PAGE_SIZE, 0,
			    PAGE_SIZE - len % PAGE_SIZE);
	}
	ino->size = len;
	return 0;
}

static int tmpfs_getpage(struct inode *ino, uint32_t idx, uintptr_t *pa)
{
	if (!S_ISREG(ino->mode))
		return -ENODEV;
	if (idx >= pages_for(ino->size))
		return -ENXIO;
	return page_for_write(node(ino), idx, pa);
}

static void tmpfs_evict(struct inode *ino)
{
	struct tmpfs_node *n = node(ino);

	if (S_ISREG(ino->mode)) {
		for (size_t i = 0; i < n->file.npages; i++) {
			if (n->file.pages[i]) {
				pmm_free(n->file.pages[i]);
				page_count--;
			}
		}
		kfree(n->file.pages);
	} else if (S_ISLNK(ino->mode)) {
		kfree(n->symlink);
	}
	kfree(n);
	inode_count--;
}

static ssize_t tmpfs_read(struct file *f, void *buf, size_t len, off_t *off)
{
	struct inode *ino = f->inode;
	struct tmpfs_node *n = node(ino);
	size_t done = 0;

	if (*off >= ino->size)
		return 0;
	len = MIN(len, (size_t)(ino->size - *off));
	while (done < len) {
		off_t pos = *off + done;
		size_t in = pos % PAGE_SIZE;
		size_t chunk = MIN(len - done, PAGE_SIZE - in);
		uintptr_t pa = page_at(n, pos / PAGE_SIZE);
		if (pa)
			memcpy((char *)buf + done, (char *)P2V(pa) + in, chunk);
		else
			memset((char *)buf + done, 0, chunk);
		done += chunk;
	}
	*off += done;
	return done;
}

static ssize_t tmpfs_write(struct file *f, const void *buf, size_t len,
    off_t *off)
{
	struct inode *ino = f->inode;
	struct tmpfs_node *n = node(ino);
	off_t end = *off + len;
	size_t done = 0;

	if (len == 0)
		return 0;
	if (end < *off || end > 0x7fffffff)
		return -EFBIG;
	while (done < len) {
		off_t pos = *off + done;
		size_t in = pos % PAGE_SIZE;
		size_t chunk = MIN(len - done, PAGE_SIZE - in);
		uintptr_t pa;
		int err = page_for_write(n, pos / PAGE_SIZE, &pa);
		if (err) {
			if (!done)
				return err;
			break;
		}
		memcpy((char *)P2V(pa) + in, (const char *)buf + done, chunk);
		done += chunk;
	}
	*off += done;
	if (*off > ino->size)
		ino->size = *off;
	inode_touch(ino, false, true, true);
	return done;
}

/* An unnamed file for MAP_SHARED | MAP_ANONYMOUS memory. */
struct inode *tmpfs_anon_file(off_t size)
{
	struct inode *ino = tmpfs_new_inode(S_IFREG | 0600, 0);

	if (!ino)
		return NULL;
	ino->nlink = 0;		/* freed when the last mapping goes */
	ino->size = size;
	return ino;
}

static size_t emit(char *buf, size_t space, ino_t ino, uint32_t off,
    unsigned char type, const char *name, size_t namelen)
{
	size_t reclen = ALIGN_UP(sizeof(struct __k_dirent) + namelen + 1, 4);
	struct __k_dirent *d = (struct __k_dirent *)buf;

	if (reclen > space)
		return 0;
	d->d_ino = ino;
	d->d_off = off;
	d->d_reclen = reclen;
	d->d_type = type;
	memcpy(d->d_name, name, namelen);
	d->d_name[namelen] = '\0';
	return reclen;
}

static unsigned char dtype(mode_t mode)
{
	switch (mode & S_IFMT) {
	case S_IFDIR:	return DT_DIR;
	case S_IFREG:	return DT_REG;
	case S_IFLNK:	return DT_LNK;
	case S_IFCHR:	return DT_CHR;
	case S_IFBLK:	return DT_BLK;
	case S_IFIFO:	return DT_FIFO;
	case S_IFSOCK:	return DT_SOCK;
	default:	return DT_UNKNOWN;
	}
}

/*
 * The file offset counts entries: 0 is ".", 1 is "..", and n >= 2 is the
 * (n-2)th entry in the list.
 */
static ssize_t tmpfs_readdir(struct file *f, void *buf, size_t len)
{
	struct inode *dir = f->inode;
	struct tmpfs_dirent *d = node(dir)->dir.entries;
	size_t used = 0, n;
	off_t pos = f->offset;

	for (off_t i = 2; d && i < pos; i++)
		d = d->next;

	for (;; pos++) {
		if (pos == 0) {
			n = emit((char *)buf + used, len - used, dir->ino, 1,
			    DT_DIR, ".", 1);
		} else if (pos == 1) {
			struct inode *parent = node(dir)->dir.parent;
			if (dir == vfs_root || parent == dir)
				parent = dir;
			n = emit((char *)buf + used, len - used, parent->ino, 2,
			    DT_DIR, "..", 2);
		} else if (d) {
			n = emit((char *)buf + used, len - used, d->inode->ino,
			    pos + 1, dtype(d->inode->mode), d->name, d->namelen);
			if (n)
				d = d->next;
		} else {
			break;
		}
		if (!n)
			break;
		used += n;
	}

	f->offset = pos;
	if (used == 0 && (d || pos < 2))
		return -EINVAL;	/* buffer too small for one entry */
	return used;
}

static const struct inode_ops tmpfs_dir_iops = {
	.lookup = tmpfs_lookup,
	.create = tmpfs_create,
	.link = tmpfs_link,
	.unlink = tmpfs_unlink,
	.rmdir = tmpfs_rmdir,
	.rename = tmpfs_rename,
	.symlink = tmpfs_symlink,
	.evict = tmpfs_evict,
};

static const struct inode_ops tmpfs_file_iops = {
	.readlink = tmpfs_readlink,
	.truncate = tmpfs_truncate,
	.getpage = tmpfs_getpage,
	.evict = tmpfs_evict,
};

static const struct file_ops tmpfs_dir_fops = {
	.readdir = tmpfs_readdir,
};

static const struct file_ops tmpfs_file_fops = {
	.read = tmpfs_read,
	.write = tmpfs_write,
};
