/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * procfs: process and system information as text files, mounted on
 * /proc.
 *
 *   /proc/uptime         seconds since boot
 *   /proc/meminfo        physical memory usage
 *   /proc/mounts         mounted file systems, as "dev dir type opts 0 0"
 *   /proc/partitions     disks and partitions, as on Linux: "major minor
 *                        size-in-KiB name" under a header line
 *   /proc/disks          whole disks and their models, as "name model"
 *   /proc/self           symbolic link to the caller's directory
 *   /proc/<pid>/stat     one line describing the process
 *   /proc/<pid>/exe      symbolic link to the program the process runs
 *   /proc/<pid>/fd/<n>   the process's open files; opening one gives a
 *                        duplicate of that open file (as /dev/fd does)
 *
 * Inodes are made up on lookup and freed when the last reference goes,
 * so nothing has to be updated when processes come and go.
 */
#include <blk.h>
#include <mm.h>
#include <proc.h>
#include <tty.h>
#include <vfs.h>
#include <x86.h>

enum proc_node {
	PN_ROOT,
	PN_UPTIME,
	PN_MEMINFO,
	PN_MOUNTS,
	PN_PARTITIONS,
	PN_DISKS,
	PN_SELF,
	PN_PID_DIR,
	PN_PID_STAT,
	PN_FD_DIR,
	PN_FD,
	PN_EXE,
};

#define TEXT_MAX	4096

static struct inode *proc_root;
static const struct inode_ops dir_iops, file_iops, fd_iops;
static const struct file_ops dir_fops, file_fops;

/* rdev holds the node kind and, for PN_FD, the descriptor; priv the pid. */
static enum proc_node kind(struct inode *ino)
{
	return (enum proc_node)(ino->rdev & 0xff);
}

static int node_fd(struct inode *ino)
{
	return ino->rdev >> 8;
}

static pid_t node_pid(struct inode *ino)
{
	return (pid_t)(uintptr_t)ino->priv;
}

static ino_t make_ino(enum proc_node k, pid_t pid, int fd)
{
	return 0x10000000u | ((ino_t)pid << 12) | ((ino_t)fd << 4) | k;
}

static struct file *proc_file(pid_t pid, int fd)
{
	struct proc *p = proc_find(pid);

	if (!p || fd < 0 || fd >= OPEN_MAX)
		return NULL;
	return p->fdt->file[fd];
}

static struct inode *new_node(enum proc_node k, pid_t pid, int fd)
{
	mode_t mode;

	switch (k) {
	case PN_PID_DIR:
		mode = S_IFDIR | 0555;
		break;
	case PN_FD_DIR:
		mode = S_IFDIR | 0500;
		break;
	case PN_FD:
		/* Looks like what it refers to, as fstat() would show. */
		mode = proc_file(pid, fd)->inode->mode;
		break;
	case PN_SELF:
	case PN_EXE:
		mode = S_IFLNK | 0777;
		break;
	default:
		mode = S_IFREG | 0444;
		break;
	}

	struct inode *ino = inode_alloc(DEV_PROCFS, mode);
	if (!ino)
		return NULL;
	ino->ino = make_ino(k, pid, fd);
	ino->rdev = k | (fd << 8);
	ino->priv = (void *)(uintptr_t)pid;
	ino->nlink = 0;		/* freed when the last reference is dropped */
	ino->uid = ino->gid = 0;
	if (k == PN_PID_DIR || k == PN_FD_DIR) {
		ino->iops = &dir_iops;
		ino->fops = &dir_fops;
	} else if (k == PN_FD) {
		ino->iops = &fd_iops;
	} else {
		ino->iops = &file_iops;
		ino->fops = &file_fops;
	}
	return ino;
}

static bool name_is(const char *name, size_t len, const char *s)
{
	return strlen(s) == len && memcmp(name, s, len) == 0;
}

static pid_t parse_pid(const char *name, size_t len)
{
	pid_t pid = 0;

	if (len == 0 || len > 6)
		return -1;
	for (size_t i = 0; i < len; i++) {
		if (name[i] < '0' || name[i] > '9')
			return -1;
		pid = pid * 10 + (name[i] - '0');
	}
	return pid;
}

static int proc_lookup(struct inode *dir, const char *name, size_t len,
    struct inode **out)
{
	struct inode *ino = NULL;

	if (dir == proc_root) {
		pid_t pid;
		if (name_is(name, len, "uptime"))
			ino = new_node(PN_UPTIME, 0, 0);
		else if (name_is(name, len, "meminfo"))
			ino = new_node(PN_MEMINFO, 0, 0);
		else if (name_is(name, len, "mounts"))
			ino = new_node(PN_MOUNTS, 0, 0);
		else if (name_is(name, len, "partitions"))
			ino = new_node(PN_PARTITIONS, 0, 0);
		else if (name_is(name, len, "disks"))
			ino = new_node(PN_DISKS, 0, 0);
		else if (name_is(name, len, "self"))
			ino = new_node(PN_SELF, 0, 0);
		else if ((pid = parse_pid(name, len)) > 0 && proc_find(pid))
			ino = new_node(PN_PID_DIR, pid, 0);
		else
			return -ENOENT;
	} else if (name_is(name, len, "..")) {
		if (kind(dir) == PN_FD_DIR) {
			ino = new_node(PN_PID_DIR, node_pid(dir), 0);
			if (!ino)
				return -ENOMEM;
			*out = ino;
			return 0;
		}
		*out = iget(proc_root);
		return 0;
	} else if (kind(dir) == PN_FD_DIR) {
		int fd = parse_pid(name, len);
		if (fd < 0 || !proc_file(node_pid(dir), fd))
			return -ENOENT;
		ino = new_node(PN_FD, node_pid(dir), fd);
	} else if (name_is(name, len, "stat")) {
		if (!proc_find(node_pid(dir)))
			return -ENOENT;
		ino = new_node(PN_PID_STAT, node_pid(dir), 0);
	} else if (name_is(name, len, "exe")) {
		struct proc *p = proc_find(node_pid(dir));
		if (!p || !p->exe)
			return -ENOENT;
		ino = new_node(PN_EXE, node_pid(dir), 0);
	} else if (name_is(name, len, "fd")) {
		if (!proc_find(node_pid(dir)))
			return -ENOENT;
		ino = new_node(PN_FD_DIR, node_pid(dir), 0);
	} else {
		return -ENOENT;
	}
	if (!ino)
		return -ENOMEM;
	*out = ino;
	return 0;
}

static ssize_t proc_readlink(struct inode *ino, char *buf, size_t len)
{
	char tmp[16];
	const char *target = tmp;
	size_t n;

	if (kind(ino) == PN_SELF && current) {
		snprintf(tmp, sizeof(tmp), "%d", current->tgid);
	} else if (kind(ino) == PN_EXE) {
		struct proc *p = proc_find(node_pid(ino));
		if (!p || !p->exe)
			return -ENOENT;
		target = p->exe;
	} else {
		return -EINVAL;
	}
	n = MIN(strlen(target), len);
	memcpy(buf, target, n);
	return n;
}

static char state_char(const struct proc *p)
{
	switch (p->state) {
	case P_RUNNING:
	case P_RUNNABLE:
		return 'R';
	case P_SLEEPING:
		return 'S';
	case P_STOPPED:
		return 'T';
	case P_ZOMBIE:
		return 'Z';
	default:
		return '?';
	}
}

static unsigned resident_pages(struct proc *p)
{
	unsigned n = 0;
	pde_t *pd = p->as ? p->as->pgdir : NULL;

	if (!pd)
		return 0;
	for (unsigned i = 0; i < PDX(KERNEL_BASE); i++) {
		if (!(pd[i] & PTE_P))
			continue;
		pte_t *pt = P2V(PTE_ADDR(pd[i]));
		for (unsigned j = 0; j < 1024; j++)
			if (pt[j] & PTE_P)
				n++;
	}
	return n;
}

/* Render the file's contents; returns the length. */
static int render(struct inode *ino, char *buf)
{
	switch (kind(ino)) {
	case PN_UPTIME: {
		uint64_t t = ticks;
		return snprintf(buf, TEXT_MAX, "%u.%02u\n",
		    (unsigned)(t / HZ), (unsigned)(t % HZ) * (100 / HZ));
	}
	case PN_MOUNTS: {
		size_t n, len = 0;
		const struct mount_info *m = vfs_mounts(&n);
		for (size_t i = 0; i < n && len < TEXT_MAX; i++)
			len += snprintf(buf + len, TEXT_MAX - len,
			    "%s %s %s %s 0 0\n", m[i].type, m[i].path, m[i].type,
			    m[i].dev == DEV_PROCFS ? "ro,nosuid" : "rw");
		return len;
	}
	case PN_PARTITIONS: {
		int len = snprintf(buf, TEXT_MAX, "major minor  #blocks  name\n\n");
		for (struct blkdev *d = blk_list(); d && len < TEXT_MAX;
		    d = d->next)
			len += snprintf(buf + len, TEXT_MAX - len,
			    "%4u  %7u %10llu %s\n", MAJOR(d->rdev),
			    MINOR(d->rdev), (unsigned long long)d->nsectors / 2,
			    d->name);
		return len;
	}
	case PN_DISKS: {
		int len = 0;
		for (struct blkdev *d = blk_list(); d && len < TEXT_MAX;
		    d = d->next)
			if (!d->partno)
				len += snprintf(buf + len, TEXT_MAX - len,
				    "%s %s\n", d->name,
				    d->model ? d->model : "");
		return len;
	}
	case PN_MEMINFO:
		return snprintf(buf, TEXT_MAX,
		    "MemTotal: %8u kB\nMemFree:  %8u kB\n",
		    (unsigned)(pmm_total_pages() * (PAGE_SIZE / 1024)),
		    (unsigned)(pmm_free_pages() * (PAGE_SIZE / 1024)));
	case PN_PID_STAT: {
		struct proc *p = proc_find(node_pid(ino));
		if (!p)
			return -ESRCH;
		/*
		 * pid (name) state ppid pgid sid tty uid utime stime
		 * resident-pages start-of-heap brk
		 */
		return snprintf(buf, TEXT_MAX,
		    "%d (%s) %c %d %d %d %s %u %u %u %u %u %u\n",
		    p->pid, p->name, state_char(p),
		    p->parent ? p->parent->pid : 0, p->pgid, p->sid,
		    p->ctty ? p->ctty->name : "?", (unsigned)p->cred.uid,
		    (unsigned)p->utime, (unsigned)p->stime, resident_pages(p),
		    p->as ? (unsigned)p->as->heap_start : 0,
		    p->as ? (unsigned)p->as->brk : 0);
	}
	default:
		return -EINVAL;
	}
}

static ssize_t proc_read(struct file *f, void *buf, size_t n, off_t *off)
{
	char *text = kmalloc(TEXT_MAX);
	int len;

	if (!text)
		return -ENOMEM;
	len = render(f->inode, text);
	if (len < 0) {
		kfree(text);
		return len;
	}
	if (len > TEXT_MAX - 1)
		len = TEXT_MAX - 1;
	if (*off >= len) {
		kfree(text);
		return 0;
	}
	size_t count = MIN(n, (size_t)(len - *off));
	memcpy(buf, text + *off, count);
	*off += count;
	kfree(text);
	return count;
}

static size_t emit(char *buf, size_t space, ino_t ino, off_t off,
    unsigned char type, const char *name)
{
	size_t namelen = strlen(name);
	size_t reclen = ALIGN_UP(sizeof(struct __k_dirent) + namelen + 1, 4);
	struct __k_dirent *d = (struct __k_dirent *)buf;

	if (reclen > space)
		return 0;
	d->d_ino = ino;
	d->d_off = off;
	d->d_reclen = reclen;
	d->d_type = type;
	memcpy(d->d_name, name, namelen + 1);
	return reclen;
}

/*
 * Root offsets: 0 ".", 1 "..", 2 uptime, 3 meminfo, 4 mounts, 5 self,
 * 6 partitions, 7 disks, then 8 + i for process table slot i.
 */
static ssize_t proc_readdir(struct file *f, void *out, size_t len)
{
	char *buf = out;
	struct inode *dir = f->inode;
	size_t used = 0, n;
	off_t pos = f->offset;
	char name[16];

	for (;; pos++) {
		if (kind(dir) == PN_FD_DIR) {
			pid_t pid = node_pid(dir);
			if (pos == 0)
				n = emit(buf + used, len - used, dir->ino, 1,
				    DT_DIR, ".");
			else if (pos == 1)
				n = emit(buf + used, len - used,
				    make_ino(PN_PID_DIR, pid, 0), 2, DT_DIR, "..");
			else if (pos - 2 < OPEN_MAX) {
				if (!proc_file(pid, pos - 2))
					continue;
				snprintf(name, sizeof(name), "%d", (int)(pos - 2));
				n = emit(buf + used, len - used,
				    make_ino(PN_FD, pid, pos - 2), pos + 1,
				    DT_UNKNOWN, name);
			} else
				break;
		} else if (dir != proc_root) {
			if (pos == 0)
				n = emit(buf + used, len - used, dir->ino, 1,
				    DT_DIR, ".");
			else if (pos == 1)
				n = emit(buf + used, len - used, proc_root->ino,
				    2, DT_DIR, "..");
			else if (pos == 2)
				n = emit(buf + used, len - used,
				    make_ino(PN_PID_STAT, node_pid(dir), 0), 3,
				    DT_REG, "stat");
			else if (pos == 3)
				n = emit(buf + used, len - used,
				    make_ino(PN_FD_DIR, node_pid(dir), 0), 4,
				    DT_DIR, "fd");
			else if (pos == 4)
				n = emit(buf + used, len - used,
				    make_ino(PN_EXE, node_pid(dir), 0), 5,
				    DT_LNK, "exe");
			else
				break;
		} else if (pos == 0) {
			n = emit(buf + used, len - used, dir->ino, 1, DT_DIR, ".");
		} else if (pos == 1) {
			ino_t up = dir->covered ? dir->covered->ino : dir->ino;
			n = emit(buf + used, len - used, up, 2, DT_DIR, "..");
		} else if (pos == 2) {
			n = emit(buf + used, len - used, make_ino(PN_UPTIME, 0, 0),
			    3, DT_REG, "uptime");
		} else if (pos == 3) {
			n = emit(buf + used, len - used, make_ino(PN_MEMINFO, 0, 0),
			    4, DT_REG, "meminfo");
		} else if (pos == 4) {
			n = emit(buf + used, len - used, make_ino(PN_MOUNTS, 0, 0),
			    5, DT_REG, "mounts");
		} else if (pos == 5) {
			n = emit(buf + used, len - used, make_ino(PN_SELF, 0, 0),
			    6, DT_LNK, "self");
		} else if (pos == 6) {
			n = emit(buf + used, len - used,
			    make_ino(PN_PARTITIONS, 0, 0), 7, DT_REG, "partitions");
		} else if (pos == 7) {
			n = emit(buf + used, len - used, make_ino(PN_DISKS, 0, 0),
			    8, DT_REG, "disks");
		} else if (pos - 8 < NPROC) {
			struct proc *p = &ptable[pos - 8];
			if (p->state == P_UNUSED || p->state == P_EMBRYO ||
			    p->pid != p->tgid)
				continue;
			snprintf(name, sizeof(name), "%d", p->pid);
			n = emit(buf + used, len - used,
			    make_ino(PN_PID_DIR, p->pid, 0), pos + 1, DT_DIR, name);
		} else {
			break;
		}
		if (!n)
			break;
		used += n;
	}
	f->offset = pos;
	return used;
}

static const struct inode_ops dir_iops = {
	.lookup = proc_lookup,
};

static struct file *proc_open_existing(struct inode *ino)
{
	struct file *f = proc_file(node_pid(ino), node_fd(ino));

	return f ? file_get(f) : ERR_PTR(-ENOENT);
}

static const struct inode_ops file_iops = {
	.readlink = proc_readlink,
};

static const struct inode_ops fd_iops = {
	.open_existing = proc_open_existing,
};

static const struct file_ops dir_fops = {
	.readdir = proc_readdir,
};

static const struct file_ops file_fops = {
	.read = proc_read,
};

struct inode *procfs_create_root(void)
{
	proc_root = inode_alloc(DEV_PROCFS, S_IFDIR | 0555);
	if (!proc_root)
		panic("procfs: out of memory");
	proc_root->nlink = 2;
	proc_root->iops = &dir_iops;
	proc_root->fops = &dir_fops;
	return proc_root;
}
