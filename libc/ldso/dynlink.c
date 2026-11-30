/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * The dynamic linker.  libc.so is also the program interpreter
 * (/lib/ld-kestrel.so.1 is a link to it), so the C library and the
 * linker share one copy of everything.
 *
 * Start-up happens in three stages:
 *
 *  1. __dls1, entered from _dlstart with nothing relocated: apply
 *     libc.so's relative relocations.  It may not touch global data or
 *     call anything that is not static.
 *  2. __dls2: bind libc.so's symbolic relocations against itself, so that
 *     its own code works (malloc, stdio, errno...).
 *  3. Load the program's libraries, lay out TLS, relocate everything with
 *     the program first in the search order, and rebind libc.so's data
 *     references so that a variable the program copied (R_386_COPY) is
 *     the one libc uses.  Then run constructors and jump to the program.
 *
 * All binding is immediate: there is no lazy PLT resolution.  dlclose()
 * never unloads anything.
 */
#include <dlfcn.h>
#include <elf.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <link.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../src/internal.h"
#include "../src/pthread_impl.h"

#define PAGE		4096u
#define PAGE_DOWN(x)	((x) & ~(uintptr_t)(PAGE - 1))
#define PAGE_UP(x)	(((x) + PAGE - 1) & ~(uintptr_t)(PAGE - 1))
#define DEFAULT_PATH	"/lib:/usr/lib"

#define HIDDEN		__attribute__((visibility("hidden")))

struct dso {
	struct dso	*next, *prev;		/* load order */
	char		*name;			/* as found: a path */
	const char	*shortname;		/* the DT_NEEDED name */
	uintptr_t	base;			/* load bias */
	Elf32_Dyn	*dynv;
	const Elf32_Phdr *phdr;
	unsigned	phnum;
	uintptr_t	lo, hi;			/* mapped address range */
	size_t		dyn[DT_NUM];
	const Elf32_Sym	*syms;
	const char	*strings;
	const uint32_t	*hashtab;
	const uint32_t	*ghashtab;
	struct dso	**deps;			/* NULL-terminated */
	size_t		tls_id;
	size_t		tls_offset;		/* static TLS, or 0 */
	uintptr_t	relro_lo, relro_hi;
	int		refs;
	bool		global;
	bool		relocated;
	bool		constructed;
	struct dso	*fini_next;		/* construction order, reversed */
};

static struct dso ldso, *head, *tail, *main_dso;
static struct dso *fini_head;
static bool startup = true;
static char errbuf[256];
static bool have_error;
static pthread_mutex_t dl_lock = PTHREAD_RECURSIVE_MUTEX_INITIALIZER_NP;
static const char *lib_path;		/* LD_LIBRARY_PATH */
static struct __pthread builtin_tcb;	/* until the real one exists */

void __dls1(uintptr_t *sp, Elf32_Dyn *dynv) HIDDEN;
_Noreturn void __dls2(uintptr_t base, uintptr_t *sp) HIDDEN;
_Noreturn void __dl_jump(uintptr_t *sp, uintptr_t entry) HIDDEN;
extern int __libc_dynamic;
extern void (*__libc_fini_hook)(void);

/* Stage 1 */

void __dls1(uintptr_t *sp, Elf32_Dyn *dynv)
{
	uintptr_t *auxv, base = 0;
	size_t rel = 0, relsz = 0;
	int argc = (int)sp[0];
	char **envp = (char **)(sp + 1 + argc + 1);

	while (*envp)
		envp++;
	for (auxv = (uintptr_t *)(envp + 1); auxv[0]; auxv += 2)
		if (auxv[0] == AT_BASE)
			base = auxv[1];

	for (; dynv->d_tag; dynv++) {
		if (dynv->d_tag == DT_REL)
			rel = dynv->d_un.d_ptr;
		else if (dynv->d_tag == DT_RELSZ)
			relsz = dynv->d_un.d_val;
	}
	const Elf32_Rel *r = (const Elf32_Rel *)(base + rel);
	for (size_t i = 0; i < relsz / sizeof(*r); i++)
		if (ELF32_R_TYPE(r[i].r_info) == R_386_RELATIVE)
			*(uintptr_t *)(base + r[i].r_offset) += base;

	__dls2(base, sp);
}

/* Errors */

static void error(const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	vsnprintf(errbuf, sizeof(errbuf), fmt, ap);
	va_end(ap);
	have_error = true;
	if (startup) {
		dprintf(2, "ld-kestrel: %s\n", errbuf);
		_exit(127);
	}
}

/* Dynamic section and symbols */

static void decode_dyn(struct dso *d)
{
	for (Elf32_Dyn *v = d->dynv; v->d_tag; v++) {
		if (v->d_tag >= 0 && v->d_tag < DT_NUM)
			d->dyn[v->d_tag] = v->d_un.d_val;
		else if (v->d_tag == DT_GNU_HASH)
			d->ghashtab = (const uint32_t *)(d->base + v->d_un.d_ptr);
	}
	d->syms = (const Elf32_Sym *)(d->base + d->dyn[DT_SYMTAB]);
	d->strings = (const char *)(d->base + d->dyn[DT_STRTAB]);
	if (d->dyn[DT_HASH])
		d->hashtab = (const uint32_t *)(d->base + d->dyn[DT_HASH]);
}

static uint32_t sysv_hash(const char *s)
{
	uint32_t h = 0, g;

	for (; *s; s++) {
		h = (h << 4) + (unsigned char)*s;
		if ((g = h & 0xf0000000))
			h ^= g >> 24;
		h &= ~g;
	}
	return h;
}

static uint32_t gnu_hash(const char *s)
{
	uint32_t h = 5381;

	for (; *s; s++)
		h = h * 33 + (unsigned char)*s;
	return h;
}

/*
 * A symbol that can satisfy a reference.  A non-PIC program that takes a
 * function's address makes its PLT entry the function's address for
 * everyone: its dynamic symbol table then has the function undefined
 * but with a value.  That serves every reference except the program's
 * own PLT slot, which needs the real definition (need_def).
 */
static bool usable_for(const Elf32_Sym *sym, bool need_def)
{
	unsigned type = ELF32_ST_TYPE(sym->st_info);
	unsigned bind = ELF32_ST_BIND(sym->st_info);

	if (sym->st_shndx == SHN_UNDEF &&
	    (need_def || !sym->st_value || type != STT_FUNC))
		return false;
	if (bind != STB_GLOBAL && bind != STB_WEAK && bind != STB_GNU_UNIQUE)
		return false;
	if (ELF32_ST_VISIBILITY(sym->st_other) == STV_HIDDEN)
		return false;
	return type == STT_NOTYPE || type == STT_OBJECT || type == STT_FUNC ||
	    type == STT_COMMON || type == STT_TLS || type == STT_GNU_IFUNC;
}

static bool usable(const Elf32_Sym *sym)
{
	return usable_for(sym, true);
}

/* Find a defined symbol in one object, or NULL. */
static const Elf32_Sym *find_in(struct dso *d, const char *name,
    uint32_t gh, uint32_t sh, bool need_def)
{
	if (d->ghashtab) {
		const uint32_t *t = d->ghashtab;
		uint32_t nbuckets = t[0], symoffset = t[1];
		uint32_t bloom_size = t[2], shift = t[3];
		const uint32_t *bloom = t + 4;
		const uint32_t *buckets = bloom + bloom_size;
		const uint32_t *chain = buckets + nbuckets;
		uint32_t word = bloom[(gh / 32) % bloom_size];
		uint32_t mask = 1u << (gh % 32) | 1u << ((gh >> shift) % 32);

		if ((word & mask) != mask)
			return NULL;
		uint32_t i = buckets[gh % nbuckets];
		if (i < symoffset)
			return NULL;
		for (;; i++) {
			uint32_t ch = chain[i - symoffset];
			if ((ch | 1) == (gh | 1)) {
				const Elf32_Sym *sym = &d->syms[i];
				if (!strcmp(name, d->strings + sym->st_name) &&
				    usable_for(sym, need_def))
					return sym;
			}
			if (ch & 1)
				return NULL;
		}
	}
	if (d->hashtab) {
		uint32_t nbucket = d->hashtab[0];
		const uint32_t *buckets = d->hashtab + 2;
		const uint32_t *chain = buckets + nbucket;

		for (uint32_t i = buckets[sh % nbucket]; i; i = chain[i]) {
			const Elf32_Sym *sym = &d->syms[i];
			if (!strcmp(name, d->strings + sym->st_name) &&
			    usable_for(sym, need_def))
				return sym;
		}
	}
	return NULL;
}

/* How many entries the dynamic symbol table has. */
static size_t count_syms(struct dso *d)
{
	if (d->hashtab)
		return d->hashtab[1];
	if (!d->ghashtab)
		return 0;
	const uint32_t *t = d->ghashtab;
	uint32_t nbuckets = t[0], symoffset = t[1], bloom_size = t[2];
	const uint32_t *buckets = t + 4 + bloom_size;
	const uint32_t *chain = buckets + nbuckets;
	uint32_t last = 0;

	for (uint32_t i = 0; i < nbuckets; i++)
		if (buckets[i] > last)
			last = buckets[i];
	if (last < symoffset)
		return symoffset;
	while (!(chain[last - symoffset] & 1))
		last++;
	return last + 1;
}

struct symdef {
	const Elf32_Sym	*sym;
	struct dso	*dso;
};

/* Breadth-first list of an object and everything it depends on. */
static struct dso **closure(struct dso *root, size_t *count)
{
	size_t cap = 16, n = 0;
	struct dso **list = malloc(cap * sizeof(*list));

	if (!list)
		return NULL;
	list[n++] = root;
	for (size_t i = 0; i < n; i++) {
		for (struct dso **dep = list[i]->deps; dep && *dep; dep++) {
			size_t j;
			for (j = 0; j < n && list[j] != *dep; j++)
				;
			if (j < n)
				continue;
			if (n == cap) {
				struct dso **nl = realloc(list,
				    (cap *= 2) * sizeof(*list));
				if (!nl) {
					free(list);
					return NULL;
				}
				list = nl;
			}
			list[n++] = *dep;
		}
	}
	*count = n;
	return list;
}

/*
 * Look a symbol up: every global object in load order, then the
 * requester's own dependencies (which matter for RTLD_LOCAL objects).
 * skip excludes one object (the program itself, for R_386_COPY).
 */
static struct symdef lookup(const char *name, struct dso *requester,
    struct dso *skip, bool need_def)
{
	uint32_t gh = gnu_hash(name), sh = sysv_hash(name);
	struct symdef def = { NULL, NULL };

	for (struct dso *d = head; d; d = d->next) {
		if (!d->global || d == skip)
			continue;
		if ((def.sym = find_in(d, name, gh, sh, need_def))) {
			def.dso = d;
			return def;
		}
	}
	if (requester && !requester->global) {
		size_t n;
		struct dso **list = closure(requester, &n);
		for (size_t i = 0; list && i < n; i++) {
			if (list[i] == skip)
				continue;
			if ((def.sym = find_in(list[i], name, gh, sh,
			    need_def))) {
				def.dso = list[i];
				break;
			}
		}
		free(list);
	}
	return def;
}

/* Relocation */

enum reloc_pass {
	RELOC_ALL,		/* an ordinary object */
	RELOC_SELF,		/* stage 2: libc.so against itself */
	RELOC_REBIND,		/* stage 3: libc.so's data references */
};

static void do_relocs(struct dso *d, const Elf32_Rel *rel, size_t size,
    enum reloc_pass pass)
{
	for (size_t i = 0; i < size / sizeof(*rel); i++) {
		unsigned type = ELF32_R_TYPE(rel[i].r_info);
		unsigned symi = ELF32_R_SYM(rel[i].r_info);
		uintptr_t *addr = (uintptr_t *)(d->base + rel[i].r_offset);
		const Elf32_Sym *sym = symi ? &d->syms[symi] : NULL;
		const char *name = sym ? d->strings + sym->st_name : "";
		struct symdef def = { sym, d };
		uintptr_t value = 0;

		if (type == R_386_NONE)
			continue;
		if (type == R_386_RELATIVE) {
			if (pass == RELOC_ALL)
				*addr += d->base;
			continue;
		}
		if (pass == RELOC_REBIND && type != R_386_GLOB_DAT &&
		    type != R_386_JMP_SLOT)
			continue;

		if (sym && ELF32_ST_BIND(sym->st_info) != STB_LOCAL) {
			if (pass == RELOC_SELF) {
				def.sym = find_in(d, name, gnu_hash(name),
				    sysv_hash(name), true);
				def.dso = d;
			} else {
				def = lookup(name, d,
				    type == R_386_COPY ? d : NULL,
				    type == R_386_JMP_SLOT || type == R_386_COPY);
			}
			if (!def.sym) {
				if (ELF32_ST_BIND(sym->st_info) == STB_WEAK ||
				    pass == RELOC_SELF) {
					def.dso = NULL;
				} else {
					error("%s: symbol not found: %s",
					    d->name, name);
					continue;
				}
			}
		}
		if (def.sym && def.dso)
			value = def.dso->base + def.sym->st_value;
		if (def.sym && def.dso &&
		    ELF32_ST_TYPE(def.sym->st_info) == STT_GNU_IFUNC)
			value = ((uintptr_t (*)(void))value)();

		switch (type) {
		case R_386_32:
			*addr += value;
			break;
		case R_386_PC32:
			*addr += value - (uintptr_t)addr;
			break;
		case R_386_GLOB_DAT:
		case R_386_JMP_SLOT:
			*addr = value;
			break;
		case R_386_COPY:
			if (def.sym)
				memcpy(addr, (void *)value, sym->st_size);
			break;
		case R_386_TLS_DTPMOD32:
			*addr = def.dso ? def.dso->tls_id : d->tls_id;
			break;
		case R_386_TLS_DTPOFF32:
			*addr += def.sym && symi ? def.sym->st_value : 0;
			break;
		case R_386_TLS_TPOFF:
		case R_386_TLS_TPOFF32: {
			struct dso *m = def.dso ? def.dso : d;
			if (!m->tls_offset) {
				error("%s: initial-exec TLS in a library loaded "
				    "at run time", d->name);
				break;
			}
			uintptr_t off = symi ? def.sym->st_value : 0;
			if (type == R_386_TLS_TPOFF)
				*addr += off - m->tls_offset;
			else
				*addr += m->tls_offset - off;
			break;
		}
		case R_386_IRELATIVE:
			*addr = ((uintptr_t (*)(void))(d->base + *addr))();
			break;
		default:
			error("%s: unsupported relocation type %u", d->name, type);
		}
	}
}

static void relocate(struct dso *d, enum reloc_pass pass)
{
	if (d->dyn[DT_REL])
		do_relocs(d, (const Elf32_Rel *)(d->base + d->dyn[DT_REL]),
		    d->dyn[DT_RELSZ], pass);
	if (d->dyn[DT_JMPREL] && d->dyn[DT_PLTREL] == DT_REL)
		do_relocs(d, (const Elf32_Rel *)(d->base + d->dyn[DT_JMPREL]),
		    d->dyn[DT_PLTRELSZ], pass);
	if (d->dyn[DT_RELA] || d->dyn[DT_RELR])
		error("%s: RELA and RELR relocations are not supported on i386",
		    d->name);
}

/* Loading */

static void scan_phdrs(struct dso *d)
{
	d->lo = UINTPTR_MAX;
	d->hi = 0;
	for (unsigned i = 0; i < d->phnum; i++) {
		const Elf32_Phdr *ph = &d->phdr[i];
		if (ph->p_type == PT_DYNAMIC) {
			d->dynv = (Elf32_Dyn *)(d->base + ph->p_vaddr);
		} else if (ph->p_type == PT_GNU_RELRO) {
			d->relro_lo = PAGE_DOWN(d->base + ph->p_vaddr);
			d->relro_hi = PAGE_DOWN(d->base + ph->p_vaddr +
			    ph->p_memsz);
		} else if (ph->p_type == PT_LOAD) {
			if (d->base + ph->p_vaddr < d->lo)
				d->lo = d->base + ph->p_vaddr;
			if (d->base + ph->p_vaddr + ph->p_memsz > d->hi)
				d->hi = d->base + ph->p_vaddr + ph->p_memsz;
		}
	}
}

static int prot_of(const Elf32_Phdr *ph)
{
	return ((ph->p_flags & PF_R) ? PROT_READ : 0) |
	    ((ph->p_flags & PF_W) ? PROT_WRITE : 0) |
	    ((ph->p_flags & PF_X) ? PROT_EXEC : 0);
}

/*
 * Map a shared object.  Its segments are mapped writable at first, so
 * that text relocations work, and get their real protection after
 * relocation (finish_mapping).
 */
static struct dso *map_library(int fd, const char *path)
{
	char buf[1024];
	Elf32_Ehdr *eh = (Elf32_Ehdr *)buf;
	ssize_t n = pread(fd, buf, sizeof(buf), 0);

	if (n < (ssize_t)sizeof(*eh) || memcmp(eh->e_ident, ELFMAG, SELFMAG) ||
	    eh->e_ident[EI_CLASS] != ELFCLASS32 || eh->e_type != ET_DYN ||
	    eh->e_machine != EM_386 ||
	    eh->e_phentsize != sizeof(Elf32_Phdr)) {
		error("%s: not an i386 shared object", path);
		return NULL;
	}
	size_t phsize = eh->e_phnum * sizeof(Elf32_Phdr);
	Elf32_Phdr *ph = malloc(phsize);
	if (!ph || pread(fd, ph, phsize, eh->e_phoff) != (ssize_t)phsize) {
		free(ph);
		error("%s: cannot read program headers", path);
		return NULL;
	}

	uintptr_t lo = UINTPTR_MAX, hi = 0;
	for (unsigned i = 0; i < eh->e_phnum; i++) {
		if (ph[i].p_type != PT_LOAD)
			continue;
		if (PAGE_DOWN(ph[i].p_vaddr) < lo)
			lo = PAGE_DOWN(ph[i].p_vaddr);
		if (ph[i].p_vaddr + ph[i].p_memsz > hi)
			hi = ph[i].p_vaddr + ph[i].p_memsz;
	}
	if (hi <= lo) {
		free(ph);
		error("%s: no loadable segments", path);
		return NULL;
	}

	/* Reserve the whole span, then put each segment in its place. */
	char *map = mmap(NULL, PAGE_UP(hi) - lo, PROT_NONE,
	    MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	if (map == MAP_FAILED) {
		free(ph);
		error("%s: out of memory", path);
		return NULL;
	}
	uintptr_t base = (uintptr_t)map - lo;
	for (unsigned i = 0; i < eh->e_phnum; i++) {
		const Elf32_Phdr *p = &ph[i];
		if (p->p_type != PT_LOAD || p->p_memsz == 0)
			continue;
		uintptr_t start = PAGE_DOWN(base + p->p_vaddr);
		uintptr_t file_end = base + p->p_vaddr + p->p_filesz;
		uintptr_t mem_end = base + p->p_vaddr + p->p_memsz;
		int prot = prot_of(p) | PROT_WRITE;
		if (p->p_filesz && mmap((void *)start, PAGE_UP(file_end) - start,
		    prot, MAP_PRIVATE | MAP_FIXED, fd,
		    PAGE_DOWN(p->p_offset)) == MAP_FAILED) {
			error("%s: cannot map a segment", path);
			goto fail;
		}
		/* The rest of the last file page, and bss beyond. */
		if (mem_end > file_end) {
			uintptr_t zero_end = PAGE_UP(file_end);
			if (p->p_filesz)
				memset((void *)file_end, 0,
				    (zero_end < mem_end ? zero_end : mem_end) -
				    file_end);
			else
				zero_end = start;
			if (PAGE_UP(mem_end) > zero_end &&
			    mmap((void *)zero_end, PAGE_UP(mem_end) - zero_end,
			    prot, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED,
			    -1, 0) == MAP_FAILED) {
				error("%s: out of memory", path);
				goto fail;
			}
		}
	}

	struct dso *d = calloc(1, sizeof(*d));
	if (!d)
		goto fail;
	d->base = base;
	d->phnum = eh->e_phnum;
	/* The program headers stay readable inside the first segment. */
	d->phdr = NULL;
	for (unsigned i = 0; i < eh->e_phnum; i++)
		if (ph[i].p_type == PT_LOAD && eh->e_phoff >= ph[i].p_offset &&
		    eh->e_phoff + phsize <= ph[i].p_offset + ph[i].p_filesz)
			d->phdr = (const Elf32_Phdr *)(base + ph[i].p_vaddr +
			    eh->e_phoff - ph[i].p_offset);
	if (!d->phdr)
		d->phdr = ph;		/* keep our copy */
	else
		free(ph);
	scan_phdrs(d);
	if (!d->dynv) {
		error("%s: no dynamic section", path);
		free(d);
		munmap(map, PAGE_UP(hi) - lo);
		return NULL;
	}
	decode_dyn(d);
	return d;
fail:
	free(ph);
	munmap(map, PAGE_UP(hi) - lo);
	return NULL;
}

/* Expand $ORIGIN in a search path to the requester's directory. */
static void expand_origin(const char *in, size_t len, const struct dso *req,
    char *out, size_t size)
{
	size_t o = 0;

	for (size_t i = 0; i < len && o + 1 < size;) {
		if (!strncmp(in + i, "$ORIGIN", 7) ||
		    !strncmp(in + i, "${ORIGIN}", 9)) {
			const char *slash = req ? strrchr(req->name, '/') : NULL;
			size_t dl = slash ? (size_t)(slash - req->name) : 1;
			const char *dir = slash ? req->name : ".";
			if (o + dl < size) {
				memcpy(out + o, dir, dl);
				o += dl;
			}
			i += in[i + 1] == '{' ? 9 : 7;
		} else {
			out[o++] = in[i++];
		}
	}
	out[o] = '\0';
}

static int search(const char *name, const char *path, const struct dso *req,
    char *buf, size_t size)
{
	while (path && *path) {
		size_t len = strcspn(path, ":");
		char dir[PATH_MAX];
		expand_origin(path, len, req, dir, sizeof(dir));
		if (snprintf(buf, size, "%s/%s", *dir ? dir : ".", name) <
		    (int)size) {
			int fd = open(buf, O_RDONLY | O_CLOEXEC);
			if (fd >= 0)
				return fd;
		}
		path += len;
		if (*path == ':')
			path++;
	}
	return -1;
}

static bool is_libc(const char *name)
{
	const char *base = strrchr(name, '/');

	base = base ? base + 1 : name;
	return !strcmp(base, "libc.so") || !strncmp(base, "libc.so.", 8) ||
	    !strcmp(base, "ld-kestrel.so.1") || !strcmp(base, "libpthread.so") ||
	    !strcmp(base, "libdl.so") || !strcmp(base, "libm.so") ||
	    !strcmp(base, "librt.so");
}

static struct dso *load_library(const char *name, struct dso *req)
{
	char path[PATH_MAX];
	struct stat st;
	int fd;

	if (is_libc(name))
		return &ldso;
	/* Already loaded under this name? */
	for (struct dso *d = head; d; d = d->next) {
		if (d->shortname && !strcmp(d->shortname, name))
			return d;
		if (!strcmp(d->name, name))
			return d;
		const char *soname = d->dyn[DT_SONAME] ?
		    d->strings + d->dyn[DT_SONAME] : NULL;
		if (soname && !strchr(name, '/') && !strcmp(soname, name))
			return d;
	}

	if (strchr(name, '/')) {
		snprintf(path, sizeof(path), "%s", name);
		fd = open(path, O_RDONLY | O_CLOEXEC);
	} else {
		const char *rpath = NULL;
		if (req && req->dyn[DT_RUNPATH])
			rpath = req->strings + req->dyn[DT_RUNPATH];
		else if (req && req->dyn[DT_RPATH])
			rpath = req->strings + req->dyn[DT_RPATH];
		fd = -1;
		if (req && req->dyn[DT_RPATH] && !req->dyn[DT_RUNPATH])
			fd = search(name, rpath, req, path, sizeof(path));
		if (fd < 0)
			fd = search(name, lib_path, req, path, sizeof(path));
		if (fd < 0 && req && req->dyn[DT_RUNPATH])
			fd = search(name, rpath, req, path, sizeof(path));
		if (fd < 0)
			fd = search(name, DEFAULT_PATH, req, path, sizeof(path));
	}
	if (fd < 0) {
		error("cannot find %s%s%s", name, req ? ", needed by " : "",
		    req ? req->name : "");
		return NULL;
	}

	/* The same file under another name is the same object. */
	if (fstat(fd, &st) == 0) {
		for (struct dso *d = head; d; d = d->next) {
			struct stat ds;
			if (d->name[0] == '/' && stat(d->name, &ds) == 0 &&
			    ds.st_dev == st.st_dev && ds.st_ino == st.st_ino) {
				close(fd);
				return d;
			}
		}
	}

	struct dso *d = map_library(fd, path);
	close(fd);
	if (!d)
		return NULL;
	d->name = strdup(path);
	d->shortname = strdup(name);
	d->prev = tail;
	tail->next = d;
	tail = d;
	return d;
}

/* Load the dependencies of every object from first onwards. */
static bool load_deps(struct dso *first)
{
	for (struct dso *d = first; d; d = d->next) {
		if (d->deps)
			continue;
		size_t n = 0;
		for (Elf32_Dyn *v = d->dynv; v->d_tag; v++)
			if (v->d_tag == DT_NEEDED)
				n++;
		d->deps = calloc(n + 1, sizeof(*d->deps));
		if (!d->deps) {
			error("out of memory");
			return false;
		}
		n = 0;
		for (Elf32_Dyn *v = d->dynv; v->d_tag; v++) {
			if (v->d_tag != DT_NEEDED)
				continue;
			struct dso *dep = load_library(d->strings + v->d_un.d_val,
			    d);
			if (!dep)
				return false;
			d->deps[n++] = dep;
		}
	}
	return true;
}

static void add_tls(struct dso *d, bool static_tls)
{
	for (unsigned i = 0; i < d->phnum; i++) {
		const Elf32_Phdr *ph = &d->phdr[i];
		if (ph->p_type != PT_TLS)
			continue;
		d->tls_id = __tls_add_module((void *)(d->base + ph->p_vaddr),
		    ph->p_filesz, ph->p_memsz, ph->p_align, static_tls);
		if (!d->tls_id)
			error("%s: too many modules with TLS", d->name);
		d->tls_offset = __tls_modules[d->tls_id].offset;
	}
}

/* Give each loaded segment its real protection, and seal RELRO. */
static void finish_mapping(struct dso *d)
{
	for (unsigned i = 0; i < d->phnum; i++) {
		const Elf32_Phdr *p = &d->phdr[i];
		if (p->p_type != PT_LOAD || (p->p_flags & PF_W))
			continue;
		uintptr_t start = PAGE_DOWN(d->base + p->p_vaddr);
		mprotect((void *)start, PAGE_UP(d->base + p->p_vaddr +
		    p->p_memsz) - start, prot_of(p));
	}
	if (d->relro_hi > d->relro_lo)
		mprotect((void *)d->relro_lo, d->relro_hi - d->relro_lo,
		    PROT_READ);
}

static void relocate_new(struct dso *first)
{
	struct dso *last = tail;

	/* Dependencies tend to come later: do them first. */
	for (struct dso *d = last; d; d = d->prev) {
		if (!d->relocated && d != &ldso) {
			relocate(d, RELOC_ALL);
			d->relocated = true;
			if (d != main_dso)
				finish_mapping(d);
		}
		if (d == first)
			break;
	}
}

/* Constructors and destructors */

static void construct(struct dso *d)
{
	if (d->constructed)
		return;
	d->constructed = true;
	for (struct dso **dep = d->deps; dep && *dep; dep++)
		construct(*dep);
	if (d == main_dso && d->dyn[DT_PREINIT_ARRAY]) {
		void (**fn)(void) = (void *)(d->base + d->dyn[DT_PREINIT_ARRAY]);
		for (size_t i = 0; i < d->dyn[DT_PREINIT_ARRAYSZ] / sizeof(*fn);
		    i++)
			fn[i]();
	}
	if (d->dyn[DT_INIT])
		((void (*)(void))(d->base + d->dyn[DT_INIT]))();
	if (d->dyn[DT_INIT_ARRAY]) {
		void (**fn)(void) = (void *)(d->base + d->dyn[DT_INIT_ARRAY]);
		for (size_t i = 0; i < d->dyn[DT_INIT_ARRAYSZ] / sizeof(*fn);
		    i++)
			fn[i]();
	}
	d->fini_next = fini_head;
	fini_head = d;
}

static void run_fini(void)
{
	for (struct dso *d = fini_head; d; d = d->fini_next) {
		if (d->dyn[DT_FINI_ARRAY]) {
			void (**fn)(void) = (void *)(d->base +
			    d->dyn[DT_FINI_ARRAY]);
			size_t n = d->dyn[DT_FINI_ARRAYSZ] / sizeof(*fn);
			while (n-- > 0)
				fn[n]();
		}
		if (d->dyn[DT_FINI])
			((void (*)(void))(d->base + d->dyn[DT_FINI]))();
	}
	fini_head = NULL;
}

/* Stages 2 and 3 */

_Noreturn void __dls2(uintptr_t base, uintptr_t *sp)
{
	int argc = (int)sp[0];
	char **argv = (char **)(sp + 1);
	char **envp = argv + argc + 1;
	char **p = envp;
	uintptr_t *auxv, entry = 0, guard = 0;
	const Elf32_Phdr *phdr = NULL;
	unsigned phnum = 0;
	const char *execfn = argc ? argv[0] : "program";
	bool secure = false;

	/* A thread pointer for errno, until the real one exists. */
	builtin_tcb.self = builtin_tcb.self2 = &builtin_tcb;
	builtin_tcb.dtv = builtin_tcb.dtv_slots;
	long sel = __syscall1(SYS_set_tls, (long)&builtin_tcb);
	__asm__ volatile("movw %w0, %%gs" : : "r"(sel));

	/* Stage 2: libc.so against itself. */
	ldso.base = base;
	ldso.name = "/lib/libc.so";
	const Elf32_Ehdr *self = (const Elf32_Ehdr *)base;
	ldso.phdr = (const Elf32_Phdr *)(base + self->e_phoff);
	ldso.phnum = self->e_phnum;
	scan_phdrs(&ldso);
	decode_dyn(&ldso);
	relocate(&ldso, RELOC_SELF);
	ldso.relocated = true;
	ldso.global = true;

	while (*p)
		p++;
	for (auxv = (uintptr_t *)(p + 1); auxv[0]; auxv += 2) {
		switch (auxv[0]) {
		case AT_PHDR:	phdr = (const void *)auxv[1]; break;
		case AT_PHNUM:	phnum = auxv[1]; break;
		case AT_ENTRY:	entry = auxv[1]; break;
		case AT_EXECFN:	execfn = (const char *)auxv[1]; break;
		case AT_SECURE:	secure = auxv[1] != 0; break;
		case AT_RANDOM:
			memcpy(&guard, (void *)auxv[1], sizeof(guard));
			break;
		}
	}
	environ = envp;
	if (!secure)
		lib_path = getenv("LD_LIBRARY_PATH");
	__tls_set_guard(guard);

	/* Stage 3: the program and its libraries. */
	static struct dso app;
	main_dso = &app;
	app.name = (char *)execfn;
	app.phdr = phdr;
	app.phnum = phnum;
	for (unsigned i = 0; i < phnum; i++)
		if (phdr[i].p_type == PT_PHDR)
			app.base = (uintptr_t)phdr - phdr[i].p_vaddr;
	scan_phdrs(&app);
	if (!app.dynv)
		error("%s: not a dynamically linked program", execfn);
	decode_dyn(&app);
	app.global = true;

	head = tail = &app;
	app.next = &ldso;
	ldso.prev = &app;
	tail = &ldso;
	if (!load_deps(&app))
		_exit(127);
	for (struct dso *d = head; d; d = d->next)
		d->global = true;

	for (struct dso *d = head; d; d = d->next)
		add_tls(d, true);
	__tls_init_main();

	relocate_new(&ldso);	/* the libraries after libc.so */
	/* Programs may have copied libc's data: point libc at the copies. */
	relocate(&ldso, RELOC_REBIND);
	relocate(&app, RELOC_ALL);
	app.relocated = true;

	__libc_dynamic = 1;
	__libc_fini_hook = run_fini;
	startup = false;
	construct(&app);
	__dl_jump(sp, entry);
}

/* The public interface */

void *dlopen(const char *file, int mode)
{
	struct dso *d, *old_tail;

	if (!file)
		return main_dso;
	pthread_mutex_lock(&dl_lock);
	have_error = false;
	old_tail = tail;
	d = load_library(file, NULL);
	if (d && d != &ldso && old_tail != tail && !load_deps(old_tail->next))
		d = NULL;
	if (!d) {
		/* Nothing is unloaded on failure; the objects just sit. */
		pthread_mutex_unlock(&dl_lock);
		return NULL;
	}
	for (struct dso *n = old_tail->next; n; n = n->next)
		add_tls(n, false);
	if (old_tail->next) {
		relocate_new(old_tail->next);
		if (have_error) {
			pthread_mutex_unlock(&dl_lock);
			return NULL;
		}
	}
	if (mode & RTLD_GLOBAL) {
		size_t n;
		struct dso **list = closure(d, &n);
		for (size_t i = 0; list && i < n; i++)
			list[i]->global = true;
		free(list);
	}
	d->refs++;
	construct(d);
	pthread_mutex_unlock(&dl_lock);
	return d;
}

static struct dso *containing(uintptr_t addr)
{
	for (struct dso *d = head; d; d = d->next)
		if (addr >= d->lo && addr < d->hi)
			return d;
	return NULL;
}

static void *symbol_address(struct symdef def)
{
	if (ELF32_ST_TYPE(def.sym->st_info) == STT_TLS) {
		struct tls_index { size_t module, offset; } ti = {
			def.dso->tls_id, def.sym->st_value
		};
		return __tls_get_addr((void *)&ti);
	}
	uintptr_t v = def.dso->base + def.sym->st_value;
	if (ELF32_ST_TYPE(def.sym->st_info) == STT_GNU_IFUNC)
		v = ((uintptr_t (*)(void))v)();
	return (void *)v;
}

void *dlsym(void *restrict handle, const char *restrict name)
{
	struct symdef def = { NULL, NULL };
	uint32_t gh = gnu_hash(name), sh = sysv_hash(name);

	pthread_mutex_lock(&dl_lock);
	have_error = false;
	if (handle == RTLD_DEFAULT) {
		def = lookup(name, NULL, NULL, false);
	} else if (handle == RTLD_NEXT) {
		struct dso *caller = containing(
		    (uintptr_t)__builtin_return_address(0));
		for (struct dso *d = caller ? caller->next : NULL; d;
		    d = d->next) {
			if (d->global &&
			    (def.sym = find_in(d, name, gh, sh, false))) {
				def.dso = d;
				break;
			}
		}
	} else {
		size_t n;
		struct dso **list = closure(handle, &n);
		for (size_t i = 0; list && i < n; i++) {
			if ((def.sym = find_in(list[i], name, gh, sh, false))) {
				def.dso = list[i];
				break;
			}
		}
		free(list);
	}
	pthread_mutex_unlock(&dl_lock);
	if (!def.sym) {
		snprintf(errbuf, sizeof(errbuf), "symbol not found: %s", name);
		have_error = true;
		return NULL;
	}
	return symbol_address(def);
}

int dlclose(void *handle)
{
	struct dso *d = handle;

	if (!d) {
		snprintf(errbuf, sizeof(errbuf), "invalid handle");
		have_error = true;
		return -1;
	}
	if (d->refs > 0)
		d->refs--;
	return 0;
}

char *dlerror(void)
{
	if (!have_error)
		return NULL;
	have_error = false;
	return errbuf;
}

int dladdr(const void *addr, Dl_info *info)
{
	uintptr_t a = (uintptr_t)addr;
	struct dso *d;

	pthread_mutex_lock(&dl_lock);
	d = containing(a);
	if (!d) {
		pthread_mutex_unlock(&dl_lock);
		return 0;
	}
	info->dli_fname = d->name;
	info->dli_fbase = (void *)d->lo;
	info->dli_sname = NULL;
	info->dli_saddr = NULL;

	size_t n = count_syms(d);
	uintptr_t best = 0;
	for (size_t i = 1; i < n; i++) {
		const Elf32_Sym *s = &d->syms[i];
		if (!usable(s) || ELF32_ST_TYPE(s->st_info) == STT_TLS)
			continue;
		uintptr_t v = d->base + s->st_value;
		if (v <= a && v >= best && (a < v + s->st_size ||
		    !s->st_size)) {
			best = v;
			info->dli_sname = d->strings + s->st_name;
			info->dli_saddr = (void *)v;
		}
	}
	pthread_mutex_unlock(&dl_lock);
	return 1;
}

int dl_iterate_phdr(int (*cb)(struct dl_phdr_info *, size_t, void *),
    void *data)
{
	int ret = 0;

	for (struct dso *d = head; d && !ret; d = d->next) {
		struct dl_phdr_info info = {
			.dlpi_addr = d->base,
			.dlpi_name = d == main_dso ? "" : d->name,
			.dlpi_phdr = d->phdr,
			.dlpi_phnum = d->phnum,
			.dlpi_tls_modid = d->tls_id,
			.dlpi_tls_data = d->tls_id ?
			    __self()->dtv_slots[d->tls_id] : NULL,
		};
		ret = cb(&info, sizeof(info), data);
	}
	return ret;
}
