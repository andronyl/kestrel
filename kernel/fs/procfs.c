/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * procfs: process and system information as text files, mounted on
 * /proc.
 *
 *   /proc/uptime         seconds since boot
 *   /proc/meminfo        physical memory usage
 *   /proc/self           symbolic link to the caller's directory
 *   /proc/<pid>/stat     one line describing the process
 *
 * Inodes are made up on lookup and freed when the last reference goes,
 * so nothing has to be updated when processes come and go.
 */
#include <mm.h>
#include <proc.h>
#include <tty.h>
#include <vfs.h>
#include <x86.h>

enum proc_node {
	PN_ROOT,
	PN_UPTIME,
	PN_MEMINFO,
	PN_SELF,
	PN_PID_DIR,
	PN_PID_STAT,
};

#define TEXT_MAX	512

static struct inode *proc_root;
static const struct inode_ops dir_iops, file_iops;
static const struct file_ops dir_fops, file_fops;

/* The node kind lives in rdev and the pid in priv. */
static enum proc_node kind(struct inode *ino)
{
	return (enum proc_node)ino->rdev;
}

static pid_t node_pid(struct inode *ino)
{
	return (pid_t)(uintptr_t)ino->priv;
}

static ino_t make_ino(enum proc_node k, pid_t pid)
{
	return 0x10000000u | ((ino_t)pid << 4) | k;
}

static struct inode *new_node(enum proc_node k, pid_t pid)
{
	mode_t mode;

	switch (k) {
	case PN_PID_DIR:
		mode = S_IFDIR | 0555;
		break;
	case PN_SELF:
		mode = S_IFLNK | 0777;
		break;
	default:
		mode = S_IFREG | 0444;
		break;
	}

	struct inode *ino = inode_alloc(DEV_PROCFS, mode);
	if (!ino)
		return NULL;
	ino->ino = make_ino(k, pid);
	ino->rdev = k;
	ino->priv = (void *)(uintptr_t)pid;
	ino->nlink = 0;		/* freed when the last reference is dropped */
	ino->uid = ino->gid = 0;
	if (k == PN_PID_DIR) {
		ino->iops = &dir_iops;
		ino->fops = &dir_fops;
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
			ino = new_node(PN_UPTIME, 0);
		else if (name_is(name, len, "meminfo"))
			ino = new_node(PN_MEMINFO, 0);
		else if (name_is(name, len, "self"))
			ino = new_node(PN_SELF, 0);
		else if ((pid = parse_pid(name, len)) > 0 && proc_find(pid))
			ino = new_node(PN_PID_DIR, pid);
		else
			return -ENOENT;
	} else if (name_is(name, len, "..")) {
		*out = iget(proc_root);
		return 0;
	} else if (name_is(name, len, "stat")) {
		if (!proc_find(node_pid(dir)))
			return -ENOENT;
		ino = new_node(PN_PID_STAT, node_pid(dir));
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
	int n;

	if (kind(ino) != PN_SELF || !current)
		return -EINVAL;
	n = snprintf(tmp, sizeof(tmp), "%d", current->pid);
	n = MIN((size_t)n, len);
	memcpy(buf, tmp, n);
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
	pde_t *pd = p->as.pgdir;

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
		    (unsigned)p->as.heap_start, (unsigned)p->as.brk);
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
 * Root offsets: 0 ".", 1 "..", 2 uptime, 3 meminfo, 4 self, then 5 + i
 * for process table slot i.
 */
static ssize_t proc_readdir(struct file *f, void *out, size_t len)
{
	char *buf = out;
	struct inode *dir = f->inode;
	size_t used = 0, n;
	off_t pos = f->offset;
	char name[16];

	for (;; pos++) {
		if (dir != proc_root) {
			if (pos == 0)
				n = emit(buf + used, len - used, dir->ino, 1,
				    DT_DIR, ".");
			else if (pos == 1)
				n = emit(buf + used, len - used, proc_root->ino,
				    2, DT_DIR, "..");
			else if (pos == 2)
				n = emit(buf + used, len - used,
				    make_ino(PN_PID_STAT, node_pid(dir)), 3,
				    DT_REG, "stat");
			else
				break;
		} else if (pos == 0) {
			n = emit(buf + used, len - used, dir->ino, 1, DT_DIR, ".");
		} else if (pos == 1) {
			ino_t up = dir->covered ? dir->covered->ino : dir->ino;
			n = emit(buf + used, len - used, up, 2, DT_DIR, "..");
		} else if (pos == 2) {
			n = emit(buf + used, len - used, make_ino(PN_UPTIME, 0),
			    3, DT_REG, "uptime");
		} else if (pos == 3) {
			n = emit(buf + used, len - used, make_ino(PN_MEMINFO, 0),
			    4, DT_REG, "meminfo");
		} else if (pos == 4) {
			n = emit(buf + used, len - used, make_ino(PN_SELF, 0),
			    5, DT_LNK, "self");
		} else if (pos - 5 < NPROC) {
			struct proc *p = &ptable[pos - 5];
			if (p->state == P_UNUSED || p->state == P_EMBRYO)
				continue;
			snprintf(name, sizeof(name), "%d", p->pid);
			n = emit(buf + used, len - used,
			    make_ino(PN_PID_DIR, p->pid), pos + 1, DT_DIR, name);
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

static const struct inode_ops file_iops = {
	.readlink = proc_readlink,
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
