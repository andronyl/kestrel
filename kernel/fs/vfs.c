/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * Virtual file system layer: inode lifetime, path resolution and the
 * namespace operations behind open(), mkdir(), unlink() and friends.
 *
 * Inodes are reference counted.  An inode stays alive while it has links
 * (nlink > 0) or references (refcount > 0); the file system's evict hook
 * runs when both reach zero.  Lookup functions return referenced inodes
 * which the caller must iput().
 */
#include <proc.h>
#include <sys.h>
#include <vfs.h>

#include <abi/inotify.h>

#include <abi/statvfs.h>

struct inode *vfs_root;
static ino_t next_ino = 1;

static const struct cred root_cred;

static const struct cred *cred(void)
{
	return current ? &current->cred : &root_cred;
}

static struct inode *cwd(void)
{
	if (current && current->at_base)
		return current->at_base;
	return current && current->cwd ? current->cwd : vfs_root;
}

/* Resolve the second path of rename/link from at_base2, if set. */
static int lookup_second_parent(const char *path, struct inode **dir,
    const char **name, size_t *len)
{
	struct inode *saved = current ? current->at_base : NULL;
	int err;

	if (current && current->at_base2)
		current->at_base = current->at_base2;
	err = vfs_lookup_parent(path, dir, name, len);
	if (current)
		current->at_base = saved;
	return err;
}

void vfs_now(struct __k_timespec *ts)
{
	clock_realtime(ts);
}

struct inode *inode_alloc(dev_t dev, mode_t mode)
{
	struct inode *ino = kzalloc(sizeof(*ino));

	if (!ino)
		return NULL;
	ino->ino = next_ino++;
	ino->dev = dev;
	ino->mode = mode;
	ino->refcount = 1;
	ino->uid = cred()->euid;
	ino->gid = cred()->egid;
	vfs_now(&ino->mtime);
	ino->atime = ino->ctime = ino->mtime;
	return ino;
}

struct inode *iget(struct inode *ino)
{
	ino->refcount++;
	return ino;
}

static void inode_free(struct inode *ino)
{
	if (ino->iops && ino->iops->evict)
		ino->iops->evict(ino);
	kfree(ino);
}

void iput(struct inode *ino)
{
	if (!ino)
		return;
	assert(ino->refcount > 0);
	if (--ino->refcount == 0 && ino->nlink == 0)
		inode_free(ino);
}

/* Called by file systems after dropping the last link to an inode. */
void inode_unlinked(struct inode *ino)
{
	if (ino->refcount == 0 && ino->nlink == 0)
		inode_free(ino);
}

void inode_touch(struct inode *ino, bool atime, bool mtime, bool ctime)
{
	struct __k_timespec now;

	vfs_now(&now);
	if (atime)
		ino->atime = now;
	if (mtime)
		ino->mtime = now;
	if (ctime)
		ino->ctime = now;
}

/* mask is a combination of R_OK, W_OK and X_OK. */
int inode_permission(struct inode *ino, int mask)
{
	const struct cred *c = cred();
	mode_t bits;

	if (c->euid == 0) {
		/* Root may execute only what someone may execute. */
		if ((mask & X_OK) && !S_ISDIR(ino->mode) &&
		    !(ino->mode & (S_IXUSR | S_IXGRP | S_IXOTH)))
			return -EACCES;
		return 0;
	}
	if (c->euid == ino->uid)
		bits = ino->mode >> 6;
	else if (c->egid == ino->gid)
		bits = ino->mode >> 3;
	else
		bits = ino->mode;
	return ((bits & mask & 7) == (mask & 7)) ? 0 : -EACCES;
}

#define MAX_MOUNTS	8

static struct mount_info mounts[MAX_MOUNTS];
static size_t nmounts;

void vfs_mount(struct inode *mountpoint, struct inode *root, const char *path,
    const char *type)
{
	mountpoint->mounted = iget(root);
	root->covered = iget(mountpoint);
	assert(nmounts < MAX_MOUNTS);
	mounts[nmounts++] = (struct mount_info){ path, type, root->dev };
}

const struct mount_info *vfs_mounts(size_t *count)
{
	*count = nmounts;
	return mounts;
}

void vfs_init(void)
{
	vfs_root = tmpfs_create_root();
	if (!vfs_root)
		panic("vfs: cannot create root file system");
	mounts[nmounts++] = (struct mount_info){ "/", "tmpfs", DEV_TMPFS };
}

/*
 * tmpfs keeps file data in page frames, so it can grow until RAM runs
 * out.  Inodes and directory entries live on the kernel heap.  The pseudo
 * file systems hold no data at all.
 */
void vfs_statvfs(struct inode *ino, struct __k_statvfs *st)
{
	memset(st, 0, sizeof(*st));
	st->f_bsize = st->f_frsize = PAGE_SIZE;
	st->f_namemax = NAME_MAX;
	st->f_fsid = ino->dev;
	if (ino->dev == DEV_TMPFS) {
		size_t total, used;
		kheap_stats(&total, &used);
		st->f_bfree = st->f_bavail = pmm_free_pages();
		st->f_blocks = tmpfs_page_count() + st->f_bfree;
		/* An inode costs a few hundred bytes of heap. */
		st->f_ffree = st->f_favail = (total - used) / 256;
		st->f_files = tmpfs_inode_count() + st->f_ffree;
	} else if (ino->dev == DEV_PROCFS) {
		st->f_flag = ST_RDONLY | ST_NOSUID;
	} else {
		st->f_flag = ST_NOSUID;
	}
}

/* The magic number Linux gives a file system of this type. */
static uint32_t fs_magic(dev_t dev)
{
	static const struct {
		const char	*type;
		uint32_t	magic;
	} types[] = {
		{ "tmpfs", TMPFS_MAGIC }, { "procfs", PROC_SUPER_MAGIC },
		{ "devfs", DEVFS_SUPER_MAGIC }, { "ext2", EXT2_SUPER_MAGIC },
		{ "vfat", MSDOS_SUPER_MAGIC },
	};

	switch (dev) {
	case DEV_PIPEFS:	return PIPEFS_MAGIC;
	case DEV_SOCKFS:	return SOCKFS_MAGIC;
	case DEV_ANONFS:	return ANON_INODE_FS_MAGIC;
	}
	for (size_t i = 0; i < nmounts; i++) {
		if (mounts[i].dev != dev)
			continue;
		for (size_t t = 0; t < ARRAY_SIZE(types); t++)
			if (strcmp(mounts[i].type, types[t].type) == 0)
				return types[t].magic;
	}
	return 0;
}

void vfs_statfs(struct inode *ino, struct __k_statfs *sf)
{
	struct __k_statvfs st;

	vfs_statvfs(ino, &st);
	memset(sf, 0, sizeof(*sf));
	sf->f_type = fs_magic(ino->dev);
	sf->f_bsize = st.f_bsize;
	sf->f_frsize = st.f_frsize;
	sf->f_blocks = st.f_blocks;
	sf->f_bfree = st.f_bfree;
	sf->f_bavail = st.f_bavail;
	sf->f_files = st.f_files;
	sf->f_ffree = st.f_ffree;
	sf->f_fsid[0] = st.f_fsid;
	sf->f_namelen = st.f_namemax;
	sf->f_flags = st.f_flag;
}

static bool is_dot(const char *name, size_t len)
{
	return len == 1 && name[0] == '.';
}

static bool is_dotdot(const char *name, size_t len)
{
	return len == 2 && name[0] == '.' && name[1] == '.';
}

/* Look up one name in dir, crossing mount points in either direction. */
static int lookup_one(struct inode *dir, const char *name, size_t len,
    struct inode **out)
{
	struct inode *ino;
	int err;

	if (is_dot(name, len)) {
		*out = iget(dir);
		return 0;
	}
	if (is_dotdot(name, len)) {
		if (dir == vfs_root) {
			*out = iget(dir);
			return 0;
		}
		while (dir->covered)
			dir = dir->covered;
	}
	if (!dir->iops || !dir->iops->lookup)
		return -ENOTDIR;
	err = dir->iops->lookup(dir, name, len, &ino);
	if (err)
		return err;
	while (ino->mounted) {
		struct inode *root = iget(ino->mounted);
		iput(ino);
		ino = root;
	}
	*out = ino;
	return 0;
}

static int walk(struct inode *start, const char *path, int flags,
    struct inode **out, int *links);

static int follow_link(struct inode *dir, struct inode *link,
    struct inode **out, int *links)
{
	char *target;
	ssize_t n;
	int err;

	if (++*links > SYMLOOP_MAX)
		return -ELOOP;
	target = kmalloc(PATH_MAX);
	if (!target)
		return -ENOMEM;
	n = link->iops->readlink(link, target, PATH_MAX - 1);
	if (n < 0) {
		kfree(target);
		return n;
	}
	target[n] = '\0';
	err = walk(dir, target, LOOKUP_FOLLOW, out, links);
	kfree(target);
	return err;
}

static int walk(struct inode *start, const char *path, int flags,
    struct inode **out, int *links)
{
	struct inode *cur;
	bool trailing_slash = false;

	if (!*path)
		return -ENOENT;
	cur = iget(*path == '/' ? vfs_root : start);

	for (;;) {
		while (*path == '/')
			path++;
		if (!*path)
			break;

		const char *name = path;
		while (*path && *path != '/')
			path++;
		size_t len = path - name;
		const char *rest = path;
		while (*rest == '/')
			rest++;
		bool last = *rest == '\0';
		if (last && *path == '/')
			trailing_slash = true;

		if (len > NAME_MAX) {
			iput(cur);
			return -ENAMETOOLONG;
		}
		if (!S_ISDIR(cur->mode)) {
			iput(cur);
			return -ENOTDIR;
		}
		int err = inode_permission(cur, X_OK);
		if (err) {
			iput(cur);
			return err;
		}

		struct inode *next;
		err = lookup_one(cur, name, len, &next);
		if (err) {
			iput(cur);
			return err;
		}
		if (S_ISLNK(next->mode) &&
		    (!last || (flags & LOOKUP_FOLLOW) || trailing_slash)) {
			struct inode *target;
			err = follow_link(cur, next, &target, links);
			iput(next);
			if (err) {
				iput(cur);
				return err;
			}
			next = target;
		}
		iput(cur);
		cur = next;
	}

	if ((trailing_slash || (flags & LOOKUP_DIR)) && !S_ISDIR(cur->mode)) {
		iput(cur);
		return -ENOTDIR;
	}
	*out = cur;
	return 0;
}

int vfs_lookup(const char *path, int flags, struct inode **out)
{
	int links = 0;

	return walk(cwd(), path, flags, out, &links);
}

/*
 * Resolve everything but the last component of path.  *name points into
 * path and is not NUL-terminated; it is empty for "/".
 */
int vfs_lookup_parent(const char *path, struct inode **dir,
    const char **name, size_t *len)
{
	size_t end = strlen(path);
	size_t start;
	int err;

	if (end == 0)
		return -ENOENT;
	while (end > 1 && path[end - 1] == '/')
		end--;
	start = end;
	while (start > 0 && path[start - 1] != '/')
		start--;
	if (end - start > NAME_MAX)
		return -ENAMETOOLONG;

	*name = path + start;
	*len = (path[start] == '/') ? 0 : end - start;

	if (start == 0) {
		*dir = iget(cwd());
		return 0;
	}

	char *prefix = kmalloc(start + 1);
	if (!prefix)
		return -ENOMEM;
	memcpy(prefix, path, start);
	prefix[start] = '\0';
	err = vfs_lookup(prefix, LOOKUP_FOLLOW | LOOKUP_DIR, dir);
	kfree(prefix);
	return err;
}

/* Check that the caller may add or remove entries in dir. */
static int may_modify_dir(struct inode *dir)
{
	if (!S_ISDIR(dir->mode))
		return -ENOTDIR;
	return inode_permission(dir, W_OK | X_OK);
}

/* The sticky bit restricts removal to the owners of the entry or dir. */
static int check_sticky(struct inode *dir, struct inode *victim)
{
	uid_t uid = cred()->euid;

	if (!(dir->mode & S_ISVTX) || uid == 0 || uid == dir->uid ||
	    uid == victim->uid)
		return 0;
	return -EPERM;
}

static int create_in(struct inode *dir, const char *name, size_t len,
    mode_t mode, dev_t rdev, struct inode **out)
{
	int err = may_modify_dir(dir);

	if (err)
		return err;
	if (!dir->iops->create)
		return -EPERM;
	err = dir->iops->create(dir, name, len, mode, rdev, out);
	if (!err) {
		inode_touch(dir, false, true, true);
		if (dir->watches)
			inotify_event(dir, IN_CREATE |
			    (S_ISDIR(mode) ? IN_ISDIR : 0), 0, name, len);
	}
	return err;
}

int vfs_open(const char *path, int flags, mode_t mode, struct file **out)
{
	struct inode *ino = NULL;
	int acc = flags & O_ACCMODE;
	bool created = false;
	int err;

	if (acc == O_ACCMODE)
		return -EINVAL;

	if (flags & O_CREAT) {
		struct inode *dir;
		const char *name;
		size_t len;

		err = vfs_lookup_parent(path, &dir, &name, &len);
		if (err)
			return err;
		if (len == 0 || is_dot(name, len) || is_dotdot(name, len) ||
		    name[len] == '/') {
			iput(dir);
			return -EISDIR;
		}
		err = lookup_one(dir, name, len, &ino);
		if (err == -ENOENT) {
			mode_t m = S_IFREG | (mode & 07777 & ~(current ?
			    current->umask : 0));
			err = create_in(dir, name, len, m, 0, &ino);
			created = err == 0;
		} else if (!err && (flags & O_EXCL)) {
			iput(ino);
			err = -EEXIST;
		} else if (!err && S_ISLNK(ino->mode) &&
		    !(flags & O_NOFOLLOW)) {
			int links = 0;
			struct inode *target;
			err = follow_link(dir, ino, &target, &links);
			iput(ino);
			ino = err ? NULL : target;
		}
		iput(dir);
		if (err)
			return err;
	} else {
		err = vfs_lookup(path, (flags & O_NOFOLLOW) ? 0 : LOOKUP_FOLLOW,
		    &ino);
		if (err)
			return err;
	}

	if (S_ISLNK(ino->mode)) {
		err = -ELOOP;
		goto out;
	}
	if (S_ISSOCK(ino->mode)) {
		err = -ENXIO;		/* sockets are reached with connect() */
		goto out;
	}
	if (ino->iops && ino->iops->open_existing) {
		struct file *f = ino->iops->open_existing(ino);
		if (IS_ERR(f)) {
			err = PTR_ERR(f);
			goto out;
		}
		/* A duplicate cannot widen the access the original grants. */
		int have = f->flags & O_ACCMODE;
		if (acc != have && have != O_RDWR) {
			file_put(f);
			err = -EACCES;
			goto out;
		}
		*out = f;
		goto out;
	}
	if ((flags & O_DIRECTORY) && !S_ISDIR(ino->mode)) {
		err = -ENOTDIR;
		goto out;
	}
	if (S_ISDIR(ino->mode) && (acc != O_RDONLY || (flags & O_TRUNC))) {
		err = -EISDIR;
		goto out;
	}

	/* The creator of a file may open it whatever mode it was given. */
	if (!created) {
		int mask = 0;
		if (acc == O_RDONLY || acc == O_RDWR)
			mask |= R_OK;
		if (acc == O_WRONLY || acc == O_RDWR || (flags & O_TRUNC))
			mask |= W_OK;
		err = inode_permission(ino, mask);
		if (err)
			goto out;
	}

	if ((flags & O_TRUNC) && !created && S_ISREG(ino->mode) &&
	    ino->iops->truncate) {
		err = ino->iops->truncate(ino, 0);
		if (err)
			goto out;
		inode_touch(ino, false, true, true);
		inotify_notify(ino, IN_MODIFY);
	}

	struct file *f = file_alloc(ino, flags & ~(O_CREAT | O_EXCL |
	    O_TRUNC | O_NOCTTY | O_CLOEXEC | O_NOFOLLOW | O_DIRECTORY));
	if (!f) {
		err = -ENOMEM;
		goto out;
	}
	if (f->fops && f->fops->open) {
		/* open() sees the full flags, e.g. O_NOCTTY for terminals. */
		int saved = f->flags;
		f->flags = flags;
		err = f->fops->open(ino, f);
		f->flags = saved;
		if (err) {
			f->fops = NULL;	/* no release() for a failed open */
			file_put(f);
			goto out;
		}
	}
	*out = f;
	inotify_notify(ino, IN_OPEN);
out:
	iput(ino);
	return err;
}

int vfs_mknod(const char *path, mode_t mode, dev_t rdev)
{
	struct inode *dir, *ino;
	const char *name;
	size_t len;
	int err;

	err = vfs_lookup_parent(path, &dir, &name, &len);
	if (err)
		return err;
	if (len == 0) {
		iput(dir);
		return -EEXIST;
	}
	err = lookup_one(dir, name, len, &ino);
	if (err == 0) {
		iput(ino);
		err = -EEXIST;
	} else if (err == -ENOENT) {
		err = create_in(dir, name, len, mode, rdev, &ino);
		if (!err)
			iput(ino);
	}
	iput(dir);
	return err;
}

int vfs_unlink(const char *path)
{
	struct inode *dir, *ino;
	const char *name;
	size_t len;
	int err;

	err = vfs_lookup_parent(path, &dir, &name, &len);
	if (err)
		return err;
	if (len == 0 || name[len] == '/') {
		err = -EISDIR;
		goto out_dir;
	}
	err = lookup_one(dir, name, len, &ino);
	if (err)
		goto out_dir;
	if (S_ISDIR(ino->mode))
		err = -EISDIR;
	else if (!(err = may_modify_dir(dir)) &&
	    !(err = check_sticky(dir, ino))) {
		err = dir->iops->unlink ? dir->iops->unlink(dir, name, len) :
		    -EPERM;
		if (!err) {
			inode_touch(dir, false, true, true);
			if (dir->watches)
				inotify_event(dir, IN_DELETE, 0, name, len);
			inotify_notify(ino, IN_ATTRIB);	/* the link count */
			if (ino->nlink == 0)
				inotify_gone(ino);
		}
	}
	iput(ino);
out_dir:
	iput(dir);
	return err;
}

int vfs_rmdir(const char *path)
{
	struct inode *dir, *ino;
	const char *name;
	size_t len;
	int err;

	err = vfs_lookup_parent(path, &dir, &name, &len);
	if (err)
		return err;
	if (len == 0) {
		err = -EBUSY;
		goto out_dir;
	}
	if (is_dot(name, len)) {
		err = -EINVAL;
		goto out_dir;
	}
	if (is_dotdot(name, len)) {
		err = -ENOTEMPTY;
		goto out_dir;
	}
	/* Look up without crossing into a mounted file system. */
	err = dir->iops->lookup(dir, name, len, &ino);
	if (err)
		goto out_dir;
	if (!S_ISDIR(ino->mode))
		err = -ENOTDIR;
	else if (ino->mounted || ino == vfs_root)
		err = -EBUSY;
	else if (!(err = may_modify_dir(dir)) &&
	    !(err = check_sticky(dir, ino))) {
		err = dir->iops->rmdir(dir, name, len);
		if (!err) {
			inode_touch(dir, false, true, true);
			if (dir->watches)
				inotify_event(dir, IN_DELETE | IN_ISDIR, 0, name,
				    len);
			inotify_gone(ino);
		}
	}
	iput(ino);
out_dir:
	iput(dir);
	return err;
}

int vfs_link(const char *oldpath, const char *newpath)
{
	struct inode *target, *dir, *existing;
	const char *name;
	size_t len;
	int err;

	err = vfs_lookup(oldpath, 0, &target);
	if (err)
		return err;
	if (S_ISDIR(target->mode)) {
		iput(target);
		return -EPERM;
	}
	err = lookup_second_parent(newpath, &dir, &name, &len);
	if (err) {
		iput(target);
		return err;
	}
	if (len == 0 || lookup_one(dir, name, len, &existing) == 0) {
		if (len)
			iput(existing);
		err = -EEXIST;
	} else if (dir->dev != target->dev) {
		err = -EXDEV;
	} else if (!(err = may_modify_dir(dir))) {
		err = dir->iops->link ? dir->iops->link(dir, name, len, target) :
		    -EPERM;
		if (!err) {
			inode_touch(dir, false, true, true);
			inode_touch(target, false, false, true);
			if (dir->watches)
				inotify_event(dir, IN_CREATE, 0, name, len);
			inotify_notify(target, IN_ATTRIB);
		}
	}
	iput(dir);
	iput(target);
	return err;
}

int vfs_rename(const char *oldpath, const char *newpath)
{
	struct inode *odir, *ndir;
	const char *oname, *nname;
	size_t olen, nlen;
	int err;

	err = vfs_lookup_parent(oldpath, &odir, &oname, &olen);
	if (err)
		return err;
	err = lookup_second_parent(newpath, &ndir, &nname, &nlen);
	if (err) {
		iput(odir);
		return err;
	}

	if (olen == 0 || nlen == 0)
		err = -EBUSY;
	else if (is_dot(oname, olen) || is_dotdot(oname, olen) ||
	    is_dot(nname, nlen) || is_dotdot(nname, nlen))
		err = -EINVAL;
	else if (odir->dev != ndir->dev)
		err = -EXDEV;
	else if (!(err = may_modify_dir(odir)) &&
	    !(err = may_modify_dir(ndir))) {
		/* What moves, and what it replaces, for inotify. */
		struct inode *moved = NULL, *replaced = NULL;
		odir->iops->lookup(odir, oname, olen, &moved);
		ndir->iops->lookup(ndir, nname, nlen, &replaced);
		err = odir->iops->rename ? odir->iops->rename(odir, oname,
		    olen, ndir, nname, nlen) : -EPERM;
		if (!err) {
			inode_touch(odir, false, true, true);
			inode_touch(ndir, false, true, true);
			uint32_t cookie = inotify_cookie();
			uint32_t isdir = moved && S_ISDIR(moved->mode) ?
			    IN_ISDIR : 0;
			if (odir->watches)
				inotify_event(odir, IN_MOVED_FROM | isdir,
				    cookie, oname, olen);
			if (ndir->watches)
				inotify_event(ndir, IN_MOVED_TO | isdir,
				    cookie, nname, nlen);
			if (moved)
				inotify_notify(moved, IN_MOVE_SELF);
			if (replaced && replaced != moved &&
			    replaced->nlink == 0)
				inotify_gone(replaced);
		}
		iput(moved);
		iput(replaced);
	}
	iput(ndir);
	iput(odir);
	return err;
}

int vfs_symlink(const char *target, const char *path)
{
	struct inode *dir, *ino;
	const char *name;
	size_t len;
	int err;

	if (!*target)
		return -ENOENT;
	err = vfs_lookup_parent(path, &dir, &name, &len);
	if (err)
		return err;
	if (len == 0 || lookup_one(dir, name, len, &ino) == 0) {
		if (len)
			iput(ino);
		err = -EEXIST;
	} else if (!(err = may_modify_dir(dir))) {
		err = dir->iops->symlink ?
		    dir->iops->symlink(dir, name, len, target) : -EPERM;
		if (!err) {
			inode_touch(dir, false, true, true);
			if (dir->watches)
				inotify_event(dir, IN_CREATE, 0, name, len);
		}
	}
	iput(dir);
	return err;
}

/* Find the name under which child appears in parent. */
static int name_in_parent(struct inode *parent, struct inode *child,
    char *name)
{
	struct file f = { .refcount = 1, .inode = parent,
	    .fops = parent->fops };
	char *buf = kmalloc(1024);
	int err = -ENOENT;
	ssize_t n;

	if (!buf)
		return -ENOMEM;
	if (!f.fops || !f.fops->readdir) {
		kfree(buf);
		return -ENOTDIR;
	}
	while ((n = f.fops->readdir(&f, buf, 1024)) > 0) {
		for (ssize_t off = 0; off < n;) {
			struct __k_dirent *d = (void *)(buf + off);
			if (d->d_ino == child->ino &&
			    strcmp(d->d_name, ".") != 0 &&
			    strcmp(d->d_name, "..") != 0) {
				strlcpy(name, d->d_name, NAME_MAX + 1);
				err = 0;
				goto out;
			}
			off += d->d_reclen;
		}
	}
	if (n < 0)
		err = n;
out:
	kfree(buf);
	return err;
}

int vfs_getcwd(struct inode *dir, char *buf, size_t size)
{
	char *path = kmalloc(PATH_MAX);
	char *name = kmalloc(NAME_MAX + 1);
	size_t pos = PATH_MAX - 1;
	struct inode *cur;
	int err = 0;

	if (!path || !name) {
		err = -ENOMEM;
		goto out;
	}
	path[pos] = '\0';
	cur = iget(dir);

	while (cur != vfs_root) {
		struct inode *child = cur, *parent;
		while (child->covered)
			child = child->covered;
		err = lookup_one(child, "..", 2, &parent);
		if (err)
			break;
		err = name_in_parent(parent, child, name);
		if (err) {
			iput(parent);
			break;
		}
		size_t len = strlen(name);
		if (len + 1 > pos) {
			iput(parent);
			err = -ENAMETOOLONG;
			break;
		}
		pos -= len;
		memcpy(path + pos, name, len);
		path[--pos] = '/';
		iput(cur);
		cur = parent;
	}
	iput(cur);
	if (err)
		goto out;

	if (pos == PATH_MAX - 1)
		path[--pos] = '/';
	size_t len = PATH_MAX - 1 - pos;
	if (len + 1 > size) {
		err = -ERANGE;
		goto out;
	}
	memcpy(buf, path + pos, len + 1);
	err = len + 1;
out:
	kfree(path);
	kfree(name);
	return err;
}

void vfs_stat(struct inode *ino, struct __k_stat *st)
{
	memset(st, 0, sizeof(*st));
	st->st_dev = ino->dev;
	st->st_ino = ino->ino;
	st->st_mode = ino->mode;
	st->st_nlink = ino->nlink;
	st->st_uid = ino->uid;
	st->st_gid = ino->gid;
	st->st_rdev = ino->rdev;
	st->st_size = ino->size;
	st->st_blksize = PAGE_SIZE;
	st->st_blocks = (ino->size + 511) / 512;
	st->st_atim = ino->atime;
	st->st_mtim = ino->mtime;
	st->st_ctim = ino->ctime;
}
