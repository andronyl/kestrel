/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * POSIX advisory record locks (fcntl F_GETLK, F_SETLK, F_SETLKW).
 *
 * Each inode keeps a list of locked byte ranges, each owned by a process.
 * A process's own locks never conflict with each other: setting a lock
 * replaces whatever the process held over that range.  Closing any
 * descriptor for the file releases all of the process's locks on it.
 */
#include <proc.h>
#include <vfs.h>

#include <abi/fcntl.h>

#define OFF_MAX		INT64_MAX

struct file_lock {
	struct file_lock	*next;
	pid_t			pid;
	short			type;
	off_t			start;
	off_t			end;	/* exclusive; OFF_MAX: to infinity */
};

static int to_range(struct file *f, const struct __k_flock *fl,
    off_t *start, off_t *end)
{
	off_t base;

	switch (fl->l_whence) {
	case SEEK_SET: base = 0; break;
	case SEEK_CUR: base = f->offset; break;
	case SEEK_END: base = f->inode->size; break;
	default: return -EINVAL;
	}
	off_t s = base + fl->l_start;
	off_t e;
	if (fl->l_len > 0) {
		e = s + fl->l_len;
	} else if (fl->l_len == 0) {
		e = OFF_MAX;
	} else {
		e = s;
		s += fl->l_len;
	}
	if (s < 0)
		return -EINVAL;
	*start = s;
	*end = e;
	return 0;
}

static struct file_lock *conflict(struct inode *ino, pid_t pid, short type,
    off_t start, off_t end)
{
	for (struct file_lock *l = ino->locks; l; l = l->next) {
		if (l->pid == pid || l->end <= start || l->start >= end)
			continue;
		if (l->type == F_WRLCK || type == F_WRLCK)
			return l;
	}
	return NULL;
}

static struct file_lock *new_lock(pid_t pid, short type, off_t start,
    off_t end)
{
	struct file_lock *l = kmalloc(sizeof(*l));

	if (l) {
		l->pid = pid;
		l->type = type;
		l->start = start;
		l->end = end;
	}
	return l;
}

/* Remove [start, end) from pid's locks, splitting where necessary. */
static int carve(struct inode *ino, pid_t pid, off_t start, off_t end)
{
	for (struct file_lock **pp = &ino->locks; *pp;) {
		struct file_lock *l = *pp;
		if (l->pid != pid || l->end <= start || l->start >= end) {
			pp = &l->next;
			continue;
		}
		if (l->start < start && l->end > end) {
			/* The hole is in the middle: keep both ends. */
			struct file_lock *tail = new_lock(pid, l->type, end, l->end);
			if (!tail)
				return -ENOLCK;
			tail->next = l->next;
			l->next = tail;
			l->end = start;
			return 0;
		}
		if (l->start < start) {
			l->end = start;
		} else if (l->end > end) {
			l->start = end;
		} else {
			*pp = l->next;
			kfree(l);
			continue;
		}
		pp = &l->next;
	}
	return 0;
}

int lock_fcntl(struct file *f, int cmd, struct __k_flock *fl)
{
	struct inode *ino = f->inode;
	pid_t pid = current->tgid;
	off_t start, end;
	int err;

	if (fl->l_type != F_RDLCK && fl->l_type != F_WRLCK &&
	    fl->l_type != F_UNLCK)
		return -EINVAL;
	err = to_range(f, fl, &start, &end);
	if (err)
		return err;

	if (cmd == F_GETLK) {
		struct file_lock *l = conflict(ino, pid, fl->l_type, start, end);
		if (!l) {
			fl->l_type = F_UNLCK;
			return 0;
		}
		fl->l_type = l->type;
		fl->l_whence = SEEK_SET;
		fl->l_start = l->start;
		fl->l_len = l->end == OFF_MAX ? 0 : l->end - l->start;
		fl->l_pid = l->pid;
		return 0;
	}

	int acc = f->flags & O_ACCMODE;
	if ((fl->l_type == F_RDLCK && acc == O_WRONLY) ||
	    (fl->l_type == F_WRLCK && acc == O_RDONLY))
		return -EBADF;

	if (fl->l_type != F_UNLCK) {
		while (conflict(ino, pid, fl->l_type, start, end)) {
			if (cmd == F_SETLK)
				return -EAGAIN;
			err = sleep_on(&ino->locks, true);
			if (err)
				return -ERESTARTNOHAND;
		}
	}

	err = carve(ino, pid, start, end);
	if (!err && fl->l_type != F_UNLCK) {
		struct file_lock *l = new_lock(pid, fl->l_type, start, end);
		if (!l)
			err = -ENOLCK;
		else {
			l->next = ino->locks;
			ino->locks = l;
		}
	}
	wakeup(&ino->locks);
	return err;
}

void lock_release(struct inode *ino, pid_t pid)
{
	for (struct file_lock **pp = &ino->locks; *pp;) {
		struct file_lock *l = *pp;
		if (l->pid == pid) {
			*pp = l->next;
			kfree(l);
		} else {
			pp = &l->next;
		}
	}
	wakeup(&ino->locks);
}
