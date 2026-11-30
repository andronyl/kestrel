/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * execve(): load a static ELF32 executable or a "#!" script.
 *
 * The new image is built in a fresh address space while the old one is
 * still intact, so any failure before the switch leaves the caller
 * untouched, as POSIX requires.
 */
#include <elf.h>
#include <proc.h>
#include <vfs.h>
#include <x86.h>

#define ARG_MAX		(128 * 1024)
#define MAX_INTERP_DEPTH 4
#define SHEBANG_MAX	128

#define AT_NULL		0
#define AT_PAGESZ	6
#define AT_ENTRY	9

/* Copy bytes into an address space that need not be the active one. */
static int as_copy_out(struct addrspace *as, uintptr_t va, const void *src,
    size_t len)
{
	const char *s = src;

	while (len) {
		pte_t *pte = as_walk(as, va, false);
		if (!pte || !(*pte & PTE_P))
			return -EFAULT;
		size_t off = va & (PAGE_SIZE - 1);
		size_t n = MIN(len, PAGE_SIZE - off);
		memcpy((char *)P2V(PTE_ADDR(*pte)) + off, s, n);
		va += n;
		s += n;
		len -= n;
	}
	return 0;
}

static int load_segment(struct addrspace *as, struct inode *ino,
    const struct elf32_phdr *ph)
{
	uintptr_t va = ph->p_vaddr;
	uint32_t flags = PTE_U | ((ph->p_flags & PF_W) ? PTE_W : 0);
	int err;

	if (ph->p_memsz < ph->p_filesz || va + ph->p_memsz < va ||
	    va < USER_BASE || va + ph->p_memsz > USTACK_TOP - USTACK_MAX)
		return -ENOEXEC;
	if (ph->p_memsz == 0)
		return 0;

	/*
	 * Record the segment as an area so that mprotect() works on it.
	 * Two segments can share a page at their boundary; that page keeps
	 * the first area, widened to allow both.
	 */
	unsigned vmflags = VM_READ | VM_MAYWRITE |
	    ((ph->p_flags & PF_W) ? VM_WRITE : 0) |
	    ((ph->p_flags & PF_X) ? VM_EXEC : 0);
	uintptr_t start = ALIGN_DOWN(va, PAGE_SIZE);
	uintptr_t end = ALIGN_UP(va + ph->p_memsz, PAGE_SIZE);
	struct vm_area *prev = as_find_area(as, start);
	if (prev) {
		prev->flags |= vmflags;
		start += PAGE_SIZE;
	}
	if (start < end) {
		err = as_map_area(as, &start, end - start, vmflags, true,
		    NULL, 0, 0);
		if (err)
			return err;
	}

	err = as_map_zero(as, va, ph->p_memsz, flags);
	if (err)
		return err;

	off_t off = ph->p_offset;
	size_t left = ph->p_filesz;
	while (left) {
		pte_t *pte = as_walk(as, va, false);
		size_t pgoff = va & (PAGE_SIZE - 1);
		size_t n = MIN(left, PAGE_SIZE - pgoff);
		ssize_t got = kernel_read(ino,
		    (char *)P2V(PTE_ADDR(*pte)) + pgoff, n, off);
		if (got < 0)
			return got;
		if ((size_t)got != n)
			return -ENOEXEC;
		va += n;
		off += n;
		left -= n;
	}
	return 0;
}

static size_t count_strings(char *const v[], size_t *bytes)
{
	size_t n = 0;

	for (; v && v[n]; n++)
		*bytes += strlen(v[n]) + 1;
	return n;
}

/*
 * Lay out the initial process stack as the i386 System V ABI describes:
 * argc, argv[], NULL, envp[], NULL, auxv[], AT_NULL, then the strings.
 */
static int build_stack(struct addrspace *as, char *const argv[],
    char *const envp[], uintptr_t entry, uintptr_t *sp_out)
{
	size_t strbytes = 0;
	size_t argc = count_strings(argv, &strbytes);
	size_t envc = count_strings(envp, &strbytes);
	uint32_t auxv[] = { AT_PAGESZ, PAGE_SIZE, AT_ENTRY, entry, AT_NULL, 0 };
	size_t vecbytes = (1 + argc + 1 + envc + 1) * 4 + sizeof(auxv);

	if (strbytes + vecbytes > ARG_MAX)
		return -E2BIG;

	uintptr_t strp = USTACK_TOP - ALIGN_UP(strbytes, 16);
	uintptr_t sp = ALIGN_DOWN(strp - vecbytes, 16);
	int err = as_map_zero(as, ALIGN_DOWN(sp, PAGE_SIZE), USTACK_TOP -
	    ALIGN_DOWN(sp, PAGE_SIZE), PTE_U | PTE_W);
	if (err)
		return err;

	uint32_t *vec = kmalloc(vecbytes);
	if (!vec)
		return -ENOMEM;

	size_t i = 0;
	vec[i++] = argc;
	for (size_t k = 0; k < argc; k++) {
		size_t len = strlen(argv[k]) + 1;
		as_copy_out(as, strp, argv[k], len);
		vec[i++] = strp;
		strp += len;
	}
	vec[i++] = 0;
	for (size_t k = 0; k < envc; k++) {
		size_t len = strlen(envp[k]) + 1;
		as_copy_out(as, strp, envp[k], len);
		vec[i++] = strp;
		strp += len;
	}
	vec[i++] = 0;
	memcpy(&vec[i], auxv, sizeof(auxv));

	err = as_copy_out(as, sp, vec, vecbytes);
	kfree(vec);
	*sp_out = sp;
	return err;
}

static int check_ehdr(const struct elf32_ehdr *eh)
{
	if (memcmp(eh->e_ident, ELFMAG, 4) != 0 ||
	    eh->e_ident[4] != ELFCLASS32 || eh->e_ident[5] != ELFDATA2LSB ||
	    eh->e_type != ET_EXEC || eh->e_machine != EM_386 ||
	    eh->e_version != EV_CURRENT ||
	    eh->e_phentsize != sizeof(struct elf32_phdr) ||
	    eh->e_phnum == 0 || eh->e_phnum > 64)
		return -ENOEXEC;
	return 0;
}

static int exec_file(const char *path, char *const argv[],
    char *const envp[], int depth);

/*
 * "#!interpreter [arg]": re-exec the interpreter with the script's path
 * inserted after it, in place of argv[0].
 */
static int exec_script(const char *path, const char *hdr, size_t len,
    char *const argv[], char *const envp[], int depth)
{
	char line[SHEBANG_MAX];
	size_t n = 0;

	if (depth >= MAX_INTERP_DEPTH)
		return -ELOOP;

	for (size_t i = 2; i < len && hdr[i] != '\n'; i++) {
		if (n + 1 >= sizeof(line))
			return -ENOEXEC;
		line[n++] = hdr[i] == '\t' ? ' ' : hdr[i];
	}
	line[n] = '\0';

	char *interp = line;
	while (*interp == ' ')
		interp++;
	if (!*interp)
		return -ENOEXEC;
	char *arg = strchr(interp, ' ');
	if (arg) {
		*arg++ = '\0';
		while (*arg == ' ')
			arg++;
		/* Trailing blanks are not part of the argument. */
		size_t alen = strlen(arg);
		while (alen && arg[alen - 1] == ' ')
			arg[--alen] = '\0';
		if (!*arg)
			arg = NULL;
	}

	size_t argc = 0;
	while (argv && argv[argc])
		argc++;
	char **nargv = kmalloc((argc + 3) * sizeof(char *));
	if (!nargv)
		return -ENOMEM;

	size_t k = 0;
	nargv[k++] = interp;
	if (arg)
		nargv[k++] = arg;
	nargv[k++] = (char *)path;
	for (size_t i = 1; i < argc; i++)
		nargv[k++] = argv[i];
	nargv[k] = NULL;

	int err = exec_file(interp, nargv, envp, depth + 1);
	kfree(nargv);
	return err;
}

/* The path as /proc/<pid>/exe shows it; NULL if memory is short. */
static char *absolute_path(const char *path)
{
	size_t len = strlen(path);
	char *buf;

	if (path[0] == '/') {
		if ((buf = kmalloc(len + 1)))
			memcpy(buf, path, len + 1);
		return buf;
	}
	if (!(buf = kmalloc(PATH_MAX)))
		return NULL;
	if (vfs_getcwd(current->cwd, buf, PATH_MAX) < 0 ||
	    strlen(buf) + len + 2 > PATH_MAX) {
		kfree(buf);
		return NULL;
	}
	if (path[0] == '.' && path[1] == '/') {
		path += 2;
		len -= 2;
	}
	size_t pos = strlen(buf);
	if (pos > 1)
		buf[pos++] = '/';
	memcpy(buf + pos, path, len + 1);
	return buf;
}

static int exec_file(const char *path, char *const argv[],
    char *const envp[], int depth)
{
	struct inode *ino;
	struct elf32_ehdr eh;
	struct elf32_phdr *ph = NULL;
	struct addrspace nas = { 0 };
	uintptr_t brk = 0, sp;
	char *exe;
	ssize_t n;
	int err;

	err = vfs_lookup(path, LOOKUP_FOLLOW, &ino);
	if (err)
		return err;
	if (!S_ISREG(ino->mode)) {
		err = -EACCES;
		goto out;
	}
	err = inode_permission(ino, X_OK);
	if (err)
		goto out;

	n = kernel_read(ino, &eh, sizeof(eh), 0);
	if (n < 0) {
		err = n;
		goto out;
	}
	if (n >= 2 && ((char *)&eh)[0] == '#' && ((char *)&eh)[1] == '!') {
		char hdr[SHEBANG_MAX];
		n = kernel_read(ino, hdr, sizeof(hdr), 0);
		iput(ino);
		return n < 0 ? n : exec_script(path, hdr, n, argv, envp, depth);
	}
	if ((size_t)n < sizeof(eh) || (err = check_ehdr(&eh)) != 0) {
		err = -ENOEXEC;
		goto out;
	}

	size_t phsize = eh.e_phnum * sizeof(*ph);
	ph = kmalloc(phsize);
	if (!ph) {
		err = -ENOMEM;
		goto out;
	}
	if (kernel_read(ino, ph, phsize, eh.e_phoff) != (ssize_t)phsize) {
		err = -ENOEXEC;
		goto out;
	}

	err = as_create(&nas);
	if (err)
		goto out;
	for (unsigned i = 0; i < eh.e_phnum; i++) {
		if (ph[i].p_type == PT_INTERP) {
			err = -ENOEXEC;	/* no dynamic linking */
			goto out;
		}
		if (ph[i].p_type != PT_LOAD)
			continue;
		err = load_segment(&nas, ino, &ph[i]);
		if (err)
			goto out;
		brk = MAX(brk, ph[i].p_vaddr + ph[i].p_memsz);
	}
	if (eh.e_entry < USER_BASE || eh.e_entry >= USER_TOP) {
		err = -ENOEXEC;
		goto out;
	}
	err = build_stack(&nas, argv, envp, eh.e_entry, &sp);
	if (err)
		goto out;
	exe = absolute_path(path);

	/* Point of no return. */
	struct proc *p = current;
	struct addrspace old = p->as;
	p->as = nas;
	p->as.heap_start = p->as.brk = ALIGN_UP(brk, PAGE_SIZE);
	p->as.stack_size = MIN(rlimit_cur(p, RLIMIT_STACK), (uint64_t)USTACK_MAX);
	nas.pgdir = NULL;
	as_activate(&p->as);
	as_destroy(&old);

	proc_set_name(p, path);
	proc_set_exe(p, exe);
	fd_close_on_exec(p);
	signal_exec_reset(p);
	fpu_reset(p);

	struct trapframe *tf = p->tf;
	tf->edi = tf->esi = tf->ebp = 0;
	tf->ebx = tf->edx = tf->ecx = tf->eax = 0;
	tf->eip = eh.e_entry;
	tf->esp = sp;
	tf->eflags = EFLAGS_IF | 0x2;
	err = 0;

out:
	if (nas.pgdir)
		as_destroy(&nas);
	kfree(ph);
	iput(ino);
	return err;
}

int do_execve(const char *path, char *const argv[], char *const envp[])
{
	return exec_file(path, argv, envp, 0);
}
