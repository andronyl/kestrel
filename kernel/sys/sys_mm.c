/* SPDX-License-Identifier: BSD-2-Clause */
/* Memory mapping: mmap, munmap, mprotect, msync, madvise. */
#include <proc.h>
#include <sys.h>
#include <vfs.h>

#include <abi/fcntl.h>
#include <abi/mman.h>

static unsigned prot_flags(int prot)
{
	return ((prot & PROT_READ) ? VM_READ : 0) |
	    ((prot & PROT_WRITE) ? VM_WRITE : 0) |
	    ((prot & PROT_EXEC) ? VM_EXEC : 0);
}

long sys_mmap(uintptr_t addr, size_t len, int prot, int flags, int fd,
    uint32_t pgoff)
{
	int type = flags & MAP_TYPE;
	unsigned vmflags = prot_flags(prot);
	struct inode *ino = NULL, *anon = NULL;
	uintptr_t phys = 0;
	int err;

	if (len == 0 || ALIGN_UP(len, PAGE_SIZE) < len ||
	    (type != MAP_SHARED && type != MAP_PRIVATE) ||
	    (prot & ~(PROT_READ | PROT_WRITE | PROT_EXEC)))
		return -EINVAL;
	if (pgoff + ALIGN_UP(len, PAGE_SIZE) / PAGE_SIZE < pgoff)
		return -EOVERFLOW;

	if (flags & MAP_ANONYMOUS) {
		vmflags |= VM_MAYWRITE;
		if (type == MAP_SHARED) {
			/* Shared anonymous memory is an unnamed file. */
			if (!(ino = anon = tmpfs_anon_file(ALIGN_UP(len,
			    PAGE_SIZE))))
				return -ENOMEM;
			vmflags |= VM_SHARED;
		}
		pgoff = 0;
	} else {
		struct file *f = fd_get(fd);
		if (!f)
			return -EBADF;
		int acc = f->flags & O_ACCMODE;
		if (acc == O_WRONLY)
			return -EACCES;
		if (type == MAP_SHARED) {
			vmflags |= VM_SHARED;
			if (acc == O_RDWR)
				vmflags |= VM_MAYWRITE;
			else if (prot & PROT_WRITE)
				return -EACCES;
		} else {
			vmflags |= VM_MAYWRITE;
		}
		if (f->fops && f->fops->mmap) {
			err = f->fops->mmap(f, (off_t)pgoff * PAGE_SIZE,
			    ALIGN_UP(len, PAGE_SIZE), &phys);
			if (err)
				return err;
			vmflags |= VM_IO | VM_SHARED;
		} else if (f->inode->iops->getpage) {
			ino = f->inode;
		} else {
			return -ENODEV;
		}
	}

	err = as_map_area(&current->as, &addr, len, vmflags,
	    (flags & MAP_FIXED) != 0, ino, pgoff, phys);
	if (anon)
		iput(anon);	/* the area holds its own reference */
	return err ? err : (long)addr;
}

long sys_munmap(uintptr_t addr, size_t len)
{
	return as_unmap(&current->as, addr, len);
}

long sys_mprotect(uintptr_t addr, size_t len, int prot)
{
	if (prot & ~(PROT_READ | PROT_WRITE | PROT_EXEC))
		return -EINVAL;
	return as_protect(&current->as, addr, len, prot_flags(prot));
}

/*
 * Shared mappings are the file's own pages, so there is nothing to write
 * back.  Only the arguments are checked.
 */
long sys_msync(uintptr_t addr, size_t len, int flags)
{
	if ((addr & (PAGE_SIZE - 1)) ||
	    (flags & ~(MS_ASYNC | MS_SYNC | MS_INVALIDATE)) ||
	    ((flags & MS_ASYNC) && (flags & MS_SYNC)))
		return -EINVAL;
	for (uintptr_t va = addr; va < addr + len; va += PAGE_SIZE)
		if (!as_find_area(&current->as, va))
			return -ENOMEM;
	return 0;
}

/* Advice is accepted and ignored. */
long sys_madvise(uintptr_t addr, size_t len, int advice)
{
	if ((addr & (PAGE_SIZE - 1)) || advice < 0 || advice > MADV_DONTNEED)
		return -EINVAL;
	return 0;
}
