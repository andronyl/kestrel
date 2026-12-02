/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _VFS_H
#define _VFS_H

#include <kernel.h>

#include <abi/dirent.h>
#include <abi/fcntl.h>
#include <abi/stat.h>
#include <abi/time.h>

#define PATH_MAX	4096
#define NAME_MAX	255
#define SYMLOOP_MAX	8

struct file;
struct inode;
struct pipe;
struct unix_sock;
struct proc;
struct inotify_watch;

struct inode_ops {
	/* Directory operations.  Names are not NUL-terminated. */
	int (*lookup)(struct inode *dir, const char *name, size_t len,
	    struct inode **out);
	int (*create)(struct inode *dir, const char *name, size_t len,
	    mode_t mode, dev_t rdev, struct inode **out);
	int (*link)(struct inode *dir, const char *name, size_t len,
	    struct inode *target);
	int (*unlink)(struct inode *dir, const char *name, size_t len);
	int (*rmdir)(struct inode *dir, const char *name, size_t len);
	int (*rename)(struct inode *odir, const char *oname, size_t olen,
	    struct inode *ndir, const char *nname, size_t nlen);
	int (*symlink)(struct inode *dir, const char *name, size_t len,
	    const char *target);
	ssize_t (*readlink)(struct inode *ino, char *buf, size_t len);

	/* Regular file operations */
	int (*truncate)(struct inode *ino, off_t len);

	/*
	 * Opening the inode yields an existing open file (/dev/fd/N), or an
	 * ERR_PTR.  Takes precedence over file_ops->open.
	 */
	struct file *(*open_existing)(struct inode *ino);

	/*
	 * Memory mapping: the physical page holding page idx of the file,
	 * created (zeroed) if the file has a hole there.  The page belongs
	 * to the file; a caller that keeps it must take its own reference.
	 * -ENXIO if idx is beyond the end of the file.
	 */
	int (*getpage)(struct inode *ino, uint32_t idx, uintptr_t *pa);

	/* Called when the last reference to an unlinked inode is dropped. */
	void (*evict)(struct inode *ino);
};

struct file_ops {
	int (*open)(struct inode *ino, struct file *f);
	void (*release)(struct file *f);
	ssize_t (*read)(struct file *f, void *buf, size_t n, off_t *off);
	ssize_t (*write)(struct file *f, const void *buf, size_t n, off_t *off);
	/* Fills buf with struct __k_dirent records; returns bytes used. */
	ssize_t (*readdir)(struct file *f, void *buf, size_t n);
	int (*ioctl)(struct file *f, unsigned long req, void *arg);
	/* POLL* bits that are ready now; absent means always ready. */
	int (*poll)(struct file *f);
	/*
	 * Device memory mapping: the physical address of the len bytes at
	 * offset off, which must be page aligned.
	 */
	int (*mmap)(struct file *f, off_t off, size_t len, uintptr_t *phys);
};

struct inode {
	ino_t		ino;
	dev_t		dev;
	mode_t		mode;
	nlink_t		nlink;
	uid_t		uid;
	gid_t		gid;
	dev_t		rdev;
	off_t		size;
	struct __k_timespec atime, mtime, ctime;

	unsigned	refcount;
	const struct inode_ops *iops;
	const struct file_ops *fops;
	void		*priv;

	struct pipe	*pipe;		/* FIFO state while open */
	struct unix_sock *sock;		/* socket bound to this name */
	struct file_lock *locks;	/* fcntl() record locks */
	struct inotify_watch *watches;	/* inotify watches on us */

	/* Mount points */
	struct inode	*mounted;	/* root of the fs mounted on us */
	struct inode	*covered;	/* if we are a root: what we cover */
};

struct file {
	unsigned	refcount;
	int		flags;		/* O_* status and access mode flags */
	off_t		offset;
	struct inode	*inode;
	const struct file_ops *fops;
	void		*priv;
};

/* Superblock-ish identities reported in st_dev. */
#define DEV_TMPFS	1
#define DEV_DEVFS	2
#define DEV_PIPEFS	3
#define DEV_PROCFS	4
#define DEV_SOCKFS	5
#define DEV_ANONFS	6	/* files with no name: inotify instances */

#define MKDEV(maj, min)	(((maj) << 8) | (min))
#define MAJOR(d)	(((d) >> 8) & 0xff)
#define MINOR(d)	((d) & 0xff)

/* vfs.c */
extern struct inode *vfs_root;

void vfs_init(void);
struct inode *inode_alloc(dev_t dev, mode_t mode);
struct inode *iget(struct inode *ino);
void iput(struct inode *ino);
void inode_touch(struct inode *ino, bool atime, bool mtime, bool ctime);
int inode_permission(struct inode *ino, int mask);
void inode_unlinked(struct inode *ino);
void vfs_mount(struct inode *mountpoint, struct inode *root, const char *path,
    const char *type);

struct mount_info {
	const char	*path;
	const char	*type;
	dev_t		dev;
};
const struct mount_info *vfs_mounts(size_t *count);
struct __k_statvfs;
void vfs_statvfs(struct inode *ino, struct __k_statvfs *st);
struct __k_statfs;
void vfs_statfs(struct inode *ino, struct __k_statfs *sf);
void vfs_now(struct __k_timespec *ts);

/* Lookup flags */
#define LOOKUP_FOLLOW	0x1	/* follow a trailing symlink */
#define LOOKUP_DIR	0x2	/* result must be a directory */

int vfs_lookup(const char *path, int flags, struct inode **out);
int vfs_lookup_parent(const char *path, struct inode **dir,
    const char **name, size_t *len);
int vfs_open(const char *path, int flags, mode_t mode, struct file **out);
int vfs_mknod(const char *path, mode_t mode, dev_t rdev);
int vfs_unlink(const char *path);
int vfs_rmdir(const char *path);
int vfs_link(const char *oldpath, const char *newpath);
int vfs_rename(const char *oldpath, const char *newpath);
int vfs_symlink(const char *target, const char *path);
int vfs_getcwd(struct inode *dir, char *buf, size_t size);
void vfs_stat(struct inode *ino, struct __k_stat *st);

/* file.c */
struct file *file_alloc(struct inode *ino, int flags);
struct file *file_get(struct file *f);
void file_put(struct file *f);
ssize_t file_read(struct file *f, void *buf, size_t n);
ssize_t file_write(struct file *f, const void *buf, size_t n);
ssize_t file_pread(struct file *f, void *buf, size_t n, off_t off);
ssize_t file_pwrite(struct file *f, const void *buf, size_t n, off_t off);
ssize_t kernel_read(struct inode *ino, void *buf, size_t n, off_t off);
int fd_alloc(struct proc *p, struct file *f, int min, int fdflags);
struct file *fd_get(int fd);
int fd_close(struct proc *p, int fd);
void fd_close_on_exec(struct proc *p);

/* lock.c */
struct __k_flock;
int lock_fcntl(struct file *f, int cmd, struct __k_flock *fl);
void lock_release(struct inode *ino, pid_t pid);

/* tmpfs.c */
struct inode *tmpfs_create_root(void);
size_t tmpfs_inode_count(void);
size_t tmpfs_page_count(void);
struct inode *tmpfs_anon_file(off_t size);

/* devfs.c */
struct inode *devfs_create_root(void);
const struct file_ops *chrdev_fops(dev_t rdev);
const struct file_ops *blkdev_fops(dev_t rdev);
void devfs_add(const char *name, mode_t mode, dev_t rdev,
    const struct file_ops *fops, void *priv);
void devfs_remove(const char *name);

/* procfs.c */
struct inode *procfs_create_root(void);

/* initrd.c */
void initrd_unpack(const void *data, size_t size);

/* inotify.c: events, from the VFS */
void inotify_event(struct inode *ino, uint32_t mask, uint32_t cookie,
    const char *name, size_t len);
void inotify_gone(struct inode *ino);
uint32_t inotify_cookie(void);

static inline void inotify_notify(struct inode *ino, uint32_t mask)
{
	if (ino->watches)
		inotify_event(ino, mask, 0, NULL, 0);
}

/* pipe.c */
int pipe_create(struct file **rd, struct file **wr);
const struct file_ops *pipe_fifo_fops(void);

#endif
