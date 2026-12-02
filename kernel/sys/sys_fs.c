/* SPDX-License-Identifier: BSD-2-Clause */
#include <proc.h>
#include <sys.h>
#include <vfs.h>

#include <abi/inotify.h>
#include <abi/socket.h>
#include <abi/statvfs.h>


/* Copy in a path argument; returns an ERR_PTR on failure. */
static char *get_path(const char *upath)
{
	char *path = user_strdup(upath, PATH_MAX);

	if (!IS_ERR(path) && !*path) {
		kfree(path);
		return ERR_PTR(-ENOENT);
	}
	return path;
}

long sys_read(int fd, void *buf, size_t n)
{
	struct file *f = fd_get(fd);

	if (!f)
		return -EBADF;
	if (n > SSIZE_MAX)
		return -EINVAL;
	if (uaccess_ok(buf, n, true))
		return -EFAULT;
	return file_read(f, buf, n);
}

/* The 64-bit offset arrives as two registers, low word first. */
long sys_pread(int fd, void *buf, size_t n, uint32_t lo, uint32_t hi)
{
	struct file *f = fd_get(fd);

	if (!f)
		return -EBADF;
	if (n > SSIZE_MAX)
		return -EINVAL;
	if (uaccess_ok(buf, n, true))
		return -EFAULT;
	return file_pread(f, buf, n, (off_t)((uint64_t)hi << 32 | lo));
}

long sys_pwrite(int fd, const void *buf, size_t n, uint32_t lo, uint32_t hi)
{
	struct file *f = fd_get(fd);

	if (!f)
		return -EBADF;
	if (n > SSIZE_MAX)
		return -EINVAL;
	if (uaccess_ok(buf, n, false))
		return -EFAULT;
	return file_pwrite(f, buf, n, (off_t)((uint64_t)hi << 32 | lo));
}

long sys_write(int fd, const void *buf, size_t n)
{
	struct file *f = fd_get(fd);

	if (!f)
		return -EBADF;
	if (n > SSIZE_MAX)
		return -EINVAL;
	if (uaccess_ok(buf, n, false))
		return -EFAULT;
	return file_write(f, buf, n);
}

long sys_open(const char *upath, int flags, mode_t mode)
{
	struct file *f;
	char *path = get_path(upath);
	long ret;

	if (IS_ERR(path))
		return PTR_ERR(path);
	ret = vfs_open(path, flags, mode, &f);
	kfree(path);
	if (ret)
		return ret;
	ret = fd_alloc(current, f, 0, (flags & O_CLOEXEC) ? FD_CLOEXEC : 0);
	if (ret < 0)
		file_put(f);
	return ret;
}

long sys_close(int fd)
{
	return fd_close(current, fd);
}

long sys_lseek(int fd, off_t *uoffset, int whence)
{
	struct file *f = fd_get(fd);
	off_t off, base;

	if (!f)
		return -EBADF;
	if (S_ISFIFO(f->inode->mode) || S_ISCHR(f->inode->mode) ||
	    S_ISSOCK(f->inode->mode))
		return S_ISCHR(f->inode->mode) ? 0 : -ESPIPE;
	if (copy_from_user(&off, uoffset, sizeof(off)))
		return -EFAULT;

	switch (whence) {
	case SEEK_SET:
		base = 0;
		break;
	case SEEK_CUR:
		base = f->offset;
		break;
	case SEEK_END:
		base = f->inode->size;
		break;
	default:
		return -EINVAL;
	}
	if ((off > 0 && base > INT64_MAX - off) || base + off < 0)
		return -EINVAL;
	f->offset = base + off;
	return copy_to_user(uoffset, &f->offset, sizeof(off_t));
}

long sys_dup(int fd)
{
	struct file *f = fd_get(fd);
	long ret;

	if (!f)
		return -EBADF;
	ret = fd_alloc(current, file_get(f), 0, 0);
	if (ret < 0)
		file_put(f);
	return ret;
}

long sys_dup2(int oldfd, int newfd)
{
	struct file *f = fd_get(oldfd);

	if (!f)
		return -EBADF;
	if (newfd < 0 || newfd >= OPEN_MAX ||
	    (uint64_t)newfd >= rlimit_cur(current, RLIMIT_NOFILE))
		return -EBADF;
	if (oldfd == newfd)
		return newfd;
	if (current->fdt->file[newfd])
		fd_close(current, newfd);
	current->fdt->file[newfd] = file_get(f);
	current->fdt->flags[newfd] = 0;
	return newfd;
}

/* dup2() with descriptor flags; the same descriptor twice is an error. */
long sys_dup3(int oldfd, int newfd, int flags)
{
	long r;

	if (oldfd == newfd || (flags & ~O_CLOEXEC))
		return -EINVAL;
	if ((r = sys_dup2(oldfd, newfd)) >= 0 && (flags & O_CLOEXEC))
		current->fdt->flags[newfd] = FD_CLOEXEC;
	return r;
}

long sys_pipe(int *ufds)
{
	return sys_pipe2(ufds, 0);
}

long sys_pipe2(int *ufds, int flags)
{
	struct file *rd, *wr;
	int fds[2], fdflags = (flags & O_CLOEXEC) ? FD_CLOEXEC : 0;
	long err;

	if (flags & ~(O_CLOEXEC | O_NONBLOCK))
		return -EINVAL;
	if (uaccess_ok(ufds, sizeof(fds), true))
		return -EFAULT;
	err = pipe_create(&rd, &wr);
	if (err)
		return err;
	if (flags & O_NONBLOCK) {
		rd->flags |= O_NONBLOCK;
		wr->flags |= O_NONBLOCK;
	}
	fds[0] = fd_alloc(current, rd, 0, fdflags);
	if (fds[0] < 0) {
		file_put(rd);
		file_put(wr);
		return fds[0];
	}
	fds[1] = fd_alloc(current, wr, 0, fdflags);
	if (fds[1] < 0) {
		fd_close(current, fds[0]);
		file_put(wr);
		return fds[1];
	}
	ufds[0] = fds[0];
	ufds[1] = fds[1];
	return 0;
}

long sys_fcntl(int fd, int cmd, uintptr_t arg)
{
	struct file *f = fd_get(fd);
	long ret;

	if (!f)
		return -EBADF;

	switch (cmd) {
	case F_DUPFD:
	case F_DUPFD_CLOEXEC:
		if (arg >= OPEN_MAX)
			return -EINVAL;
		ret = fd_alloc(current, file_get(f), arg,
		    cmd == F_DUPFD_CLOEXEC ? FD_CLOEXEC : 0);
		if (ret < 0)
			file_put(f);
		return ret;
	case F_GETFD:
		return current->fdt->flags[fd];
	case F_SETFD:
		current->fdt->flags[fd] = arg & FD_CLOEXEC;
		return 0;
	case F_GETFL:
		return f->flags;
	case F_SETFL:
		/* Only the status flags may change, not the access mode. */
		f->flags = (f->flags & ~(O_APPEND | O_NONBLOCK)) |
		    (arg & (O_APPEND | O_NONBLOCK));
		return 0;
	case F_GETLK:
	case F_SETLK:
	case F_SETLKW: {
		struct __k_flock fl;
		if (copy_from_user(&fl, (void *)arg, sizeof(fl)))
			return -EFAULT;
		ret = lock_fcntl(f, cmd, &fl);
		if (ret == 0 && cmd == F_GETLK &&
		    copy_to_user((void *)arg, &fl, sizeof(fl)))
			return -EFAULT;
		return ret;
	}
	default:
		return -EINVAL;
	}
}

long sys_ioctl(int fd, unsigned long req, void *arg)
{
	struct file *f = fd_get(fd);

	if (!f)
		return -EBADF;

	/* Requests that mean the same for every kind of file. */
	int v;
	switch (req) {
	case FIONBIO:
		if (copy_from_user(&v, arg, sizeof(v)))
			return -EFAULT;
		if (v)
			f->flags |= O_NONBLOCK;
		else
			f->flags &= ~O_NONBLOCK;
		return 0;
	case FIOCLEX:
	case FIONCLEX:
		current->fdt->flags[fd] = req == FIOCLEX ? FD_CLOEXEC : 0;
		return 0;
	case FIONREAD:
		if (S_ISREG(f->inode->mode)) {
			off_t left = f->inode->size - f->offset;
			v = left > 0 ? (left > 0x7fffffff ? 0x7fffffff : left) : 0;
			return copy_to_user(arg, &v, sizeof(v));
		}
		break;
	}
	if (!f->fops || !f->fops->ioctl)
		return -ENOTTY;
	return f->fops->ioctl(f, req, arg);
}

static long do_stat(const char *upath, struct __k_stat *ust, int flags)
{
	struct inode *ino;
	struct __k_stat st;
	char *path = get_path(upath);
	long err;

	if (IS_ERR(path))
		return PTR_ERR(path);
	err = vfs_lookup(path, flags, &ino);
	kfree(path);
	if (err)
		return err;
	vfs_stat(ino, &st);
	iput(ino);
	return copy_to_user(ust, &st, sizeof(st));
}

long sys_stat(const char *path, struct __k_stat *st)
{
	return do_stat(path, st, LOOKUP_FOLLOW);
}

long sys_lstat(const char *path, struct __k_stat *st)
{
	return do_stat(path, st, 0);
}

long sys_fstat(int fd, struct __k_stat *ust)
{
	struct file *f = fd_get(fd);
	struct __k_stat st;

	if (!f)
		return -EBADF;
	vfs_stat(f->inode, &st);
	return copy_to_user(ust, &st, sizeof(st));
}

long sys_mknod(const char *upath, mode_t mode, dev_t dev)
{
	char *path;
	long err;

	switch (mode & S_IFMT) {
	case S_IFREG:
	case S_IFIFO:
		break;
	case 0:
		mode |= S_IFREG;
		break;
	case S_IFCHR:
	case S_IFBLK:
		if (current->cred.euid != 0)
			return -EPERM;
		break;
	default:
		return -EINVAL;
	}
	path = get_path(upath);
	if (IS_ERR(path))
		return PTR_ERR(path);
	err = vfs_mknod(path, (mode & S_IFMT) |
	    (mode & 07777 & ~current->umask), dev);
	kfree(path);
	return err;
}

long sys_mkdir(const char *upath, mode_t mode)
{
	char *path = get_path(upath);
	long err;

	if (IS_ERR(path))
		return PTR_ERR(path);
	err = vfs_mknod(path, S_IFDIR | (mode & 07777 & ~current->umask), 0);
	kfree(path);
	return err;
}

/* For calls taking one path and passing it to a vfs function. */
static long path_op(const char *upath, int (*op)(const char *))
{
	char *path = get_path(upath);
	long err;

	if (IS_ERR(path))
		return PTR_ERR(path);
	err = op(path);
	kfree(path);
	return err;
}

static long path2_op(const char *upath1, const char *upath2,
    int (*op)(const char *, const char *))
{
	char *a = get_path(upath1), *b;
	long err;

	if (IS_ERR(a))
		return PTR_ERR(a);
	b = get_path(upath2);
	if (IS_ERR(b)) {
		kfree(a);
		return PTR_ERR(b);
	}
	err = op(a, b);
	kfree(b);
	kfree(a);
	return err;
}

long sys_rmdir(const char *path)
{
	return path_op(path, vfs_rmdir);
}

long sys_unlink(const char *path)
{
	return path_op(path, vfs_unlink);
}

long sys_link(const char *oldpath, const char *newpath)
{
	return path2_op(oldpath, newpath, vfs_link);
}

long sys_symlink(const char *target, const char *path)
{
	return path2_op(target, path, vfs_symlink);
}

long sys_rename(const char *oldpath, const char *newpath)
{
	return path2_op(oldpath, newpath, vfs_rename);
}

long sys_readlink(const char *upath, char *ubuf, size_t size)
{
	struct inode *ino;
	char *path, *buf;
	long ret;

	if ((ssize_t)size <= 0)
		return -EINVAL;
	path = get_path(upath);
	if (IS_ERR(path))
		return PTR_ERR(path);
	ret = vfs_lookup(path, 0, &ino);
	kfree(path);
	if (ret)
		return ret;
	if (!S_ISLNK(ino->mode) || !ino->iops->readlink) {
		iput(ino);
		return -EINVAL;
	}
	size = MIN(size, (size_t)PATH_MAX);
	buf = kmalloc(size);
	if (!buf) {
		iput(ino);
		return -ENOMEM;
	}
	ret = ino->iops->readlink(ino, buf, size);
	if (ret > 0 && copy_to_user(ubuf, buf, ret))
		ret = -EFAULT;
	kfree(buf);
	iput(ino);
	return ret;
}

long sys_getdents(int fd, void *buf, size_t n)
{
	struct file *f = fd_get(fd);

	if (!f)
		return -EBADF;
	if (!S_ISDIR(f->inode->mode) || !f->fops || !f->fops->readdir)
		return -ENOTDIR;
	if (n > SSIZE_MAX)
		n = SSIZE_MAX;
	if (uaccess_ok(buf, n, true))
		return -EFAULT;
	inode_touch(f->inode, true, false, false);
	return f->fops->readdir(f, buf, n);
}

static long set_cwd(struct inode *ino)
{
	long err;

	if (!S_ISDIR(ino->mode)) {
		iput(ino);
		return -ENOTDIR;
	}
	err = inode_permission(ino, X_OK);
	if (err) {
		iput(ino);
		return err;
	}
	iput(current->cwd);
	current->cwd = ino;
	return 0;
}

long sys_chdir(const char *upath)
{
	struct inode *ino;
	char *path = get_path(upath);
	long err;

	if (IS_ERR(path))
		return PTR_ERR(path);
	err = vfs_lookup(path, LOOKUP_FOLLOW, &ino);
	kfree(path);
	return err ? err : set_cwd(ino);
}

long sys_fchdir(int fd)
{
	struct file *f = fd_get(fd);

	if (!f)
		return -EBADF;
	return set_cwd(iget(f->inode));
}

long sys_getcwd(char *ubuf, size_t size)
{
	char *buf;
	long ret;

	if (size == 0)
		return -EINVAL;
	buf = kmalloc(PATH_MAX);
	if (!buf)
		return -ENOMEM;
	ret = vfs_getcwd(current->cwd, buf, MIN(size, (size_t)PATH_MAX));
	if (ret > 0 && copy_to_user(ubuf, buf, ret))
		ret = -EFAULT;
	kfree(buf);
	return ret;
}

long sys_umask(mode_t mask)
{
	mode_t old = current->umask;

	current->umask = mask & 0777;
	return old;
}

/* access() checks with the real, not effective, ids. */
/*
 * access() checks with the real ids, as a set-user-ID program asks what
 * its invoker may do; faccessat() with AT_EACCESS uses the effective ones.
 */
static long do_access(const char *upath, int mode, bool follow,
    bool effective)
{
	struct cred saved = current->cred;
	struct inode *ino;
	char *path;
	long err;

	if (mode & ~(R_OK | W_OK | X_OK))
		return -EINVAL;
	path = get_path(upath);
	if (IS_ERR(path))
		return PTR_ERR(path);

	if (!effective) {
		current->cred.euid = current->cred.uid;
		current->cred.egid = current->cred.gid;
	}
	err = vfs_lookup(path, follow ? LOOKUP_FOLLOW : 0, &ino);
	if (!err) {
		if (mode != F_OK)
			err = inode_permission(ino, mode);
		iput(ino);
	}
	current->cred = saved;
	kfree(path);
	return err;
}

long sys_access(const char *upath, int mode)
{
	return do_access(upath, mode, true, false);
}

static long do_truncate(struct inode *ino, off_t len)
{
	long err;

	if (len < 0)
		return -EINVAL;
	if (S_ISDIR(ino->mode))
		return -EISDIR;
	if (!S_ISREG(ino->mode) || !ino->iops || !ino->iops->truncate)
		return -EINVAL;
	err = ino->iops->truncate(ino, len);
	if (!err) {
		inode_touch(ino, false, true, true);
		inotify_notify(ino, IN_MODIFY);
	}
	return err;
}

long sys_truncate(const char *upath, uint32_t lo, uint32_t hi)
{
	struct inode *ino;
	char *path = get_path(upath);
	long err;

	if (IS_ERR(path))
		return PTR_ERR(path);
	err = vfs_lookup(path, LOOKUP_FOLLOW, &ino);
	kfree(path);
	if (err)
		return err;
	err = inode_permission(ino, W_OK);
	if (!err)
		err = do_truncate(ino, (off_t)((uint64_t)hi << 32 | lo));
	iput(ino);
	return err;
}

long sys_ftruncate(int fd, uint32_t lo, uint32_t hi)
{
	struct file *f = fd_get(fd);

	if (!f)
		return -EBADF;
	if ((f->flags & O_ACCMODE) == O_RDONLY)
		return -EINVAL;
	return do_truncate(f->inode, (off_t)((uint64_t)hi << 32 | lo));
}

static long set_mode(struct inode *ino, mode_t mode)
{
	uid_t euid = current->cred.euid;

	if (euid != 0 && euid != ino->uid)
		return -EPERM;
	/* Only members of the file's group may set its setgid bit. */
	if (euid != 0 && current->cred.egid != ino->gid)
		mode &= ~S_ISGID;
	ino->mode = (ino->mode & S_IFMT) | (mode & 07777);
	inode_touch(ino, false, false, true);
	inotify_notify(ino, IN_ATTRIB);
	return 0;
}

long sys_chmod(const char *upath, mode_t mode)
{
	struct inode *ino;
	char *path = get_path(upath);
	long err;

	if (IS_ERR(path))
		return PTR_ERR(path);
	err = vfs_lookup(path, LOOKUP_FOLLOW, &ino);
	kfree(path);
	if (err)
		return err;
	err = set_mode(ino, mode);
	iput(ino);
	return err;
}

long sys_fchmod(int fd, mode_t mode)
{
	struct file *f = fd_get(fd);

	return f ? set_mode(f->inode, mode) : -EBADF;
}

/* uid or gid of -1 means "leave unchanged". */
static long set_owner(struct inode *ino, uid_t uid, gid_t gid)
{
	const struct cred *c = &current->cred;

	if (c->euid != 0) {
		if (uid != (uid_t)-1 && uid != ino->uid)
			return -EPERM;
		if (c->euid != ino->uid)
			return -EPERM;
		if (gid != (gid_t)-1 && gid != c->egid && gid != ino->gid)
			return -EPERM;
	}
	if (uid != (uid_t)-1)
		ino->uid = uid;
	if (gid != (gid_t)-1)
		ino->gid = gid;
	if (S_ISREG(ino->mode))
		ino->mode &= ~(S_ISUID | S_ISGID);
	inode_touch(ino, false, false, true);
	inotify_notify(ino, IN_ATTRIB);
	return 0;
}

long sys_chown(const char *upath, uid_t uid, gid_t gid, int follow)
{
	struct inode *ino;
	char *path = get_path(upath);
	long err;

	if (IS_ERR(path))
		return PTR_ERR(path);
	err = vfs_lookup(path, follow ? LOOKUP_FOLLOW : 0, &ino);
	kfree(path);
	if (err)
		return err;
	err = set_owner(ino, uid, gid);
	iput(ino);
	return err;
}

long sys_fchown(int fd, uid_t uid, gid_t gid)
{
	struct file *f = fd_get(fd);

	return f ? set_owner(f->inode, uid, gid) : -EBADF;
}

/* Set atime and mtime; times NULL means "now" for both. */
static long set_times(struct inode *ino, const struct __k_timespec *utimes)
{
	struct __k_timespec times[2], now;
	long err = 0;

	vfs_now(&now);
	if (utimes) {
		if (copy_from_user(times, utimes, sizeof(times)))
			return -EFAULT;
	} else {
		times[0].tv_nsec = times[1].tv_nsec = UTIME_NOW;
	}

	/* Setting explicit times needs ownership; "now" needs write access. */
	bool explicit = false;
	for (int i = 0; i < 2; i++)
		if (times[i].tv_nsec != UTIME_NOW &&
		    times[i].tv_nsec != UTIME_OMIT)
			explicit = true;
	if (current->cred.euid != 0 && current->cred.euid != ino->uid)
		err = explicit ? -EPERM : inode_permission(ino, W_OK);
	if (err)
		return err;

	for (int i = 0; i < 2; i++) {
		struct __k_timespec *dst = i ? &ino->mtime : &ino->atime;
		if (times[i].tv_nsec == UTIME_OMIT)
			continue;
		*dst = times[i].tv_nsec == UTIME_NOW ? now : times[i];
	}
	ino->ctime = now;
	inotify_notify(ino, IN_ATTRIB);
	return 0;
}

long sys_utimens(const char *upath, const struct __k_timespec *utimes)
{
	struct inode *ino;
	char *path = get_path(upath);
	long err;

	if (IS_ERR(path))
		return PTR_ERR(path);
	err = vfs_lookup(path, LOOKUP_FOLLOW, &ino);
	kfree(path);
	if (err)
		return err;
	err = set_times(ino, utimes);
	iput(ino);
	return err;
}

long sys_statvfs(const char *upath, struct __k_statvfs *ust)
{
	struct __k_statvfs st;
	struct inode *ino;
	char *path = get_path(upath);
	long err;

	if (IS_ERR(path))
		return PTR_ERR(path);
	err = vfs_lookup(path, LOOKUP_FOLLOW, &ino);
	kfree(path);
	if (err)
		return err;
	vfs_statvfs(ino, &st);
	iput(ino);
	return copy_to_user(ust, &st, sizeof(st));
}

long sys_fstatvfs(int fd, struct __k_statvfs *ust)
{
	struct file *f = fd_get(fd);
	struct __k_statvfs st;

	if (!f)
		return -EBADF;
	vfs_statvfs(f->inode, &st);
	return copy_to_user(ust, &st, sizeof(st));
}

long sys_statfs(const char *upath, struct __k_statfs *usf)
{
	struct __k_statfs sf;
	struct inode *ino;
	char *path = get_path(upath);
	long err;

	if (IS_ERR(path))
		return PTR_ERR(path);
	err = vfs_lookup(path, LOOKUP_FOLLOW, &ino);
	kfree(path);
	if (err)
		return err;
	vfs_statfs(ino, &sf);
	iput(ino);
	return copy_to_user(usf, &sf, sizeof(sf));
}

long sys_fstatfs(int fd, struct __k_statfs *usf)
{
	struct file *f = fd_get(fd);
	struct __k_statfs sf;

	if (!f)
		return -EBADF;
	vfs_statfs(f->inode, &sf);
	return copy_to_user(usf, &sf, sizeof(sf));
}

/* ------------------------------------------------------------ *at() calls */

/*
 * Make relative paths start at dirfd for the rest of this system call.
 * An absolute path ignores dirfd altogether, even an invalid one.
 */
static long at_set(struct inode **slot, int dirfd, const char *upath)
{
	char first = 0;
	struct file *f;

	if (dirfd == AT_FDCWD || !upath)
		return 0;
	if (copy_from_user(&first, upath, 1))
		return -EFAULT;
	if (first == '/')
		return 0;
	if (!(f = fd_get(dirfd)))
		return -EBADF;
	if (!S_ISDIR(f->inode->mode))
		return -ENOTDIR;
	*slot = iget(f->inode);
	return 0;
}

static void at_clear(void)
{
	iput(current->at_base);
	iput(current->at_base2);
	current->at_base = current->at_base2 = NULL;
}

#define AT_CALL(dirfd, upath, call)					\
	({								\
		long r_ = at_set(&current->at_base, dirfd, upath);	\
		if (!r_)						\
			r_ = (call);					\
		at_clear();						\
		r_;							\
	})

long sys_openat(int dirfd, const char *path, int flags, mode_t mode)
{
	return AT_CALL(dirfd, path, sys_open(path, flags, mode));
}

long sys_fstatat(int dirfd, const char *path, struct __k_stat *st, int flag)
{
	if (flag & ~AT_SYMLINK_NOFOLLOW)
		return -EINVAL;
	return AT_CALL(dirfd, path, (flag & AT_SYMLINK_NOFOLLOW) ?
	    sys_lstat(path, st) : sys_stat(path, st));
}

long sys_faccessat(int dirfd, const char *path, int mode, int flag)
{
	if (flag & ~(AT_EACCESS | AT_SYMLINK_NOFOLLOW))
		return -EINVAL;
	return AT_CALL(dirfd, path, do_access(path, mode,
	    !(flag & AT_SYMLINK_NOFOLLOW), flag & AT_EACCESS));
}

long sys_mkdirat(int dirfd, const char *path, mode_t mode)
{
	return AT_CALL(dirfd, path, sys_mkdir(path, mode));
}

long sys_mknodat(int dirfd, const char *path, mode_t mode, dev_t dev)
{
	return AT_CALL(dirfd, path, sys_mknod(path, mode, dev));
}

long sys_unlinkat(int dirfd, const char *path, int flag)
{
	if (flag & ~AT_REMOVEDIR)
		return -EINVAL;
	return AT_CALL(dirfd, path, (flag & AT_REMOVEDIR) ? sys_rmdir(path) :
	    sys_unlink(path));
}

long sys_renameat(int olddirfd, const char *oldpath, int newdirfd,
    const char *newpath)
{
	long r = at_set(&current->at_base2, newdirfd, newpath);

	if (!r)
		r = AT_CALL(olddirfd, oldpath, sys_rename(oldpath, newpath));
	else
		at_clear();
	return r;
}

long sys_linkat(int olddirfd, const char *oldpath, int newdirfd,
    const char *newpath, int flag)
{
	if (flag & ~AT_SYMLINK_FOLLOW)
		return -EINVAL;
	long r = at_set(&current->at_base2, newdirfd, newpath);

	if (!r)
		r = AT_CALL(olddirfd, oldpath, sys_link(oldpath, newpath));
	else
		at_clear();
	return r;
}

long sys_symlinkat(const char *target, int dirfd, const char *path)
{
	return AT_CALL(dirfd, path, sys_symlink(target, path));
}

long sys_readlinkat(int dirfd, const char *path, char *buf, size_t size)
{
	return AT_CALL(dirfd, path, sys_readlink(path, buf, size));
}

long sys_fchmodat(int dirfd, const char *path, mode_t mode, int flag)
{
	/* Symbolic links have no mode of their own to change. */
	if (flag & AT_SYMLINK_NOFOLLOW)
		return -EOPNOTSUPP;
	if (flag)
		return -EINVAL;
	return AT_CALL(dirfd, path, sys_chmod(path, mode));
}

long sys_fchownat(int dirfd, const char *path, uid_t uid, gid_t gid, int flag)
{
	if (flag & ~AT_SYMLINK_NOFOLLOW)
		return -EINVAL;
	return AT_CALL(dirfd, path, sys_chown(path, uid, gid,
	    !(flag & AT_SYMLINK_NOFOLLOW)));
}

/* A NULL path means the file dirfd refers to (futimens). */
long sys_utimensat(int dirfd, const char *path,
    const struct __k_timespec *times, int flag)
{
	if (flag & ~AT_SYMLINK_NOFOLLOW)
		return -EINVAL;
	if (path)
		return AT_CALL(dirfd, path, sys_utimens(path, times));

	struct file *f = fd_get(dirfd);
	if (!f)
		return -EBADF;
	return set_times(f->inode, times);
}
