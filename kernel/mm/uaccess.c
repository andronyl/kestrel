/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * Validation of user pointers.
 *
 * Rather than recovering from faults inside copy loops, every user range
 * is checked up front and any lazily-populated or copy-on-write pages in
 * it are resolved.  The kernel is not preemptible, so nothing can change
 * the address space between the check and the access unless the system
 * call sleeps.  If it does, another thread sharing the address space may
 * unmap the range; the page fault handler copes with that (see
 * arch/i386/trap.c).
 */
#include <mm.h>
#include <proc.h>

int uaccess_ok(const void *uptr, size_t len, bool write)
{
	uintptr_t start = (uintptr_t)uptr;
	uintptr_t end = start + len;

	if (len == 0)
		return 0;
	if (end < start || start < USER_BASE || end > USER_TOP)
		return -EFAULT;

	for (uintptr_t va = ALIGN_DOWN(start, PAGE_SIZE); va < end;
	    va += PAGE_SIZE) {
		pte_t *pte = as_walk(&current->as, va, false);
		if (pte && (*pte & PTE_P) && (*pte & PTE_U) &&
		    (!write || (*pte & PTE_W)))
			continue;
		if (as_fault(&current->as, va, write) != 0)
			return -EFAULT;
	}
	return 0;
}

int copy_from_user(void *dst, const void *usrc, size_t n)
{
	if (uaccess_ok(usrc, n, false))
		return -EFAULT;
	memcpy(dst, usrc, n);
	return 0;
}

int copy_to_user(void *udst, const void *src, size_t n)
{
	if (uaccess_ok(udst, n, true))
		return -EFAULT;
	memcpy(udst, src, n);
	return 0;
}

/*
 * Copy a NUL-terminated string of at most max - 1 characters.  Returns
 * its length, -EFAULT, or -ENAMETOOLONG.
 */
long strncpy_from_user(char *dst, const char *usrc, size_t max)
{
	uintptr_t va = (uintptr_t)usrc;
	size_t n = 0;

	while (n < max) {
		size_t chunk = PAGE_SIZE - (va & (PAGE_SIZE - 1));
		if (uaccess_ok((void *)va, 1, false))
			return -EFAULT;
		for (; chunk && n < max; chunk--, n++, va++) {
			dst[n] = *(const char *)va;
			if (dst[n] == '\0')
				return n;
		}
	}
	return -ENAMETOOLONG;
}

/* Length of a user string, at most max - 1, or -EFAULT / -ENAMETOOLONG. */
long strnlen_user(const char *usrc, size_t max)
{
	uintptr_t va = (uintptr_t)usrc;
	size_t n = 0;

	while (n < max) {
		size_t chunk = PAGE_SIZE - (va & (PAGE_SIZE - 1));
		if (uaccess_ok((void *)va, 1, false))
			return -EFAULT;
		for (; chunk && n < max; chunk--, n++, va++)
			if (*(const char *)va == '\0')
				return n;
	}
	return -ENAMETOOLONG;
}

char *user_strdup(const char *usrc, size_t max)
{
	long len = strnlen_user(usrc, max);
	char *s;

	if (len < 0)
		return ERR_PTR(len);
	s = kmalloc(len + 1);
	if (!s)
		return ERR_PTR(-ENOMEM);
	memcpy(s, usrc, len + 1);
	return s;
}
