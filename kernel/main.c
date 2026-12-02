/* SPDX-License-Identifier: BSD-2-Clause */
#include <blk.h>
#include <mm.h>
#include <multiboot.h>
#include <proc.h>
#include <sys.h>
#include <trap.h>
#include <tty.h>
#include <vfs.h>
#include <x86.h>

#define DEFAULT_INIT	"/sbin/init"

static char init_path[128] = DEFAULT_INIT;

/* Recognise "init=/path" on the kernel command line. */
static void parse_cmdline(const char *cmdline)
{
	const char *p = cmdline;

	while (*p) {
		while (*p == ' ')
			p++;
		const char *word = p;
		while (*p && *p != ' ')
			p++;
		if (p - word > 5 && strncmp(word, "init=", 5) == 0) {
			size_t len = MIN((size_t)(p - word - 5),
			    sizeof(init_path) - 1);
			memcpy(init_path, word + 5, len);
			init_path[len] = '\0';
		}
	}
}

static size_t heap_size(void)
{
	size_t ram = pmm_total_pages() * PAGE_SIZE;
	size_t size = ram / 4;

	if (size < (4u << 20))
		size = 4u << 20;
	if (size > (64u << 20))
		size = 64u << 20;
	return size;
}

static void mount_initial_fs(struct multiboot_info *mbi)
{
	struct inode *dev;

	vfs_init();

	if (!(mbi->flags & MB_INFO_MODS) || mbi->mods_count == 0)
		panic("no initrd: boot with an initrd module");
	struct multiboot_module *mod = P2V(mbi->mods_addr);
	initrd_unpack(P2V(mod->mod_start), mod->mod_end - mod->mod_start);
	pmm_release(mod->mod_start, mod->mod_end);

	vfs_mknod("/dev", S_IFDIR | 0755, 0);
	if (vfs_lookup("/dev", LOOKUP_DIR, &dev))
		panic("cannot create /dev");
	vfs_mount(dev, devfs_create_root(), "/dev", "devfs");
	iput(dev);

	/* POSIX shared memory objects (shm_open) live in /dev/shm. */
	struct inode *shm, *shm_root = tmpfs_create_root();
	if (!shm_root || vfs_lookup("/dev/shm", LOOKUP_DIR, &shm))
		panic("cannot create /dev/shm");
	shm_root->mode = S_IFDIR | 01777;
	vfs_mount(shm, shm_root, "/dev/shm", "tmpfs");
	iput(shm);

	struct inode *proc;
	vfs_mknod("/proc", S_IFDIR | 0555, 0);
	if (vfs_lookup("/proc", LOOKUP_DIR, &proc))
		panic("cannot create /proc");
	vfs_mount(proc, procfs_create_root(), "/proc", "procfs");
	iput(proc);

	vfs_mknod("/tmp", S_IFDIR | 01777, 0);
}

/* Find disks: each driver registers what it finds with the block layer. */
static void storage_init(void)
{
	ata_init();
	ahci_init();
	nvme_init();
	virtio_blk_init();
}

__noreturn void kmain(uint32_t magic, uint32_t mbi_phys)
{
	struct multiboot_info *mbi = P2V(mbi_phys);

	serial_init();
	vga_init();
	printk("%s %s (i686)\n", KERNEL_NAME, KERNEL_RELEASE);
	if (magic != MULTIBOOT_BOOTLOADER_MAGIC)
		panic("not booted by a multiboot loader (magic 0x%x)", magic);

	gdt_init();
	idt_init();
	pic_init();
	fpu_init();

	pmm_init(mbi);
	vmm_init();
	kheap_init(heap_size());

	if (mbi->flags & MB_INFO_CMDLINE)
		parse_cmdline(P2V(mbi->cmdline));

	rtc_init();
	pit_init();
	console_init();
	kbd_init();
	mouse_init();
	fb_init();
	serial_enable_irq();
	storage_init();

	proc_init();
	mount_initial_fs(mbi);

	printk("starting %s\n", init_path);
	proc_spawn_init(init_path);
	scheduler();
}
