/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * kestrel-install: install the running system on a disk.
 *
 *     kestrel-install [-y] [-m] [-H HOSTNAME] DISK
 *
 * Everything on DISK is replaced by a GPT with three partitions: a BIOS
 * boot partition holding GRUB's core image, an EFI system partition with
 * GRUB for UEFI, and an ext2 root that receives a copy of the running
 * system (all of /, but not /dev, /proc, /tmp or /mnt).  The disk then
 * boots on BIOS and UEFI machines alike.
 *
 * Without -y it asks for confirmation.  -m prints machine-readable
 * progress for the graphical installer: "step N/M TEXT", "progress PCT"
 * and "error TEXT" lines.
 *
 * GRUB's images come from /usr/lib/kestrel/boot (built with the system):
 * boot.img goes in the MBR and core.img in the BIOS boot partition,
 * patched to find each other as grub-bios-setup would patch them; they
 * find the root partition by the marker file /boot/grub/kestrel-installed
 * and read /boot/grub/grub.cfg from it.
 */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define BOOTDIR		"/usr/lib/kestrel/boot"
#define TARGET		"/mnt/target"
#define SECTOR		512
#define BLKGETSIZE64	0x80041272
#define MIN_SIZE	(1ULL << 30)		/* 1 GiB */
#define NSTEPS		7

static int machine;		/* -m: progress for the graphical installer */
static int step;

static _Noreturn void fail(const char *fmt, ...)
{
	va_list ap;
	char msg[512];

	va_start(ap, fmt);
	vsnprintf(msg, sizeof(msg), fmt, ap);
	va_end(ap);
	if (machine)
		printf("error %s\n", msg);
	else
		fprintf(stderr, "kestrel-install: %s\n", msg);
	fflush(stdout);
	exit(1);
}

static void begin(const char *what)
{
	step++;
	if (machine)
		printf("step %d/%d %s\n", step, NSTEPS, what);
	else
		printf("[%d/%d] %s\n", step, NSTEPS, what);
	fflush(stdout);
}

static void progress(int pct)
{
	static int last = -1;

	if (machine && pct != last) {
		printf("progress %d\n", pct);
		fflush(stdout);
		last = pct;
	}
}

/* Run a program and wait for it; its output goes to ours. */
static void run(const char *prog, ...)
{
	char *argv[16];
	va_list ap;
	int n = 0, status;
	pid_t pid;

	argv[n++] = (char *)prog;
	va_start(ap, prog);
	while (n < 15 && (argv[n] = va_arg(ap, char *)))
		n++;
	va_end(ap);
	argv[n] = NULL;
	fflush(stdout);
	if ((pid = fork()) == 0) {
		if (machine)
			dup2(open("/dev/null", O_WRONLY), 1);
		execvp(prog, argv);
		fprintf(stderr, "%s: %s\n", prog, strerror(errno));
		_exit(127);
	}
	if (pid < 0 || waitpid(pid, &status, 0) < 0 ||
	    !WIFEXITED(status) || WEXITSTATUS(status))
		fail("%s failed", prog);
}

/* "sda" and 3 to "/dev/sda3"; "nvme0n1" and 3 to "/dev/nvme0n1p3". */
static void part_name(const char *disk, int n, char *out, size_t size)
{
	size_t len = strlen(disk);
	int digit = disk[len - 1] >= '0' && disk[len - 1] <= '9';

	snprintf(out, size, "%s%s%d", disk, digit ? "p" : "", n);
}

static void write_file(const char *path, const char *text)
{
	FILE *f = fopen(path, "w");

	if (!f || fputs(text, f) == EOF || fclose(f) == EOF)
		fail("cannot write %s: %s", path, strerror(errno));
}

static void *read_file(const char *path, size_t *len)
{
	struct stat st;
	int fd = open(path, O_RDONLY);
	char *buf;

	if (fd < 0 || fstat(fd, &st) < 0)
		fail("cannot read %s: %s", path, strerror(errno));
	buf = malloc(st.st_size);
	if (!buf || read(fd, buf, st.st_size) != st.st_size)
		fail("cannot read %s", path);
	close(fd);
	*len = st.st_size;
	return buf;
}

/* ---------------------------------------------------------- the copy */

static uint64_t total_bytes, copied_bytes;

/*
 * Mount points are made empty in the copy; the test suite, which the
 * live system carries for checking itself, is left out altogether.
 */
static int skipped(const char *path)
{
	static const char *const skip[] = { "/dev", "/proc", "/tmp", "/mnt" };

	for (size_t i = 0; i < sizeof(skip) / sizeof(skip[0]); i++)
		if (!strcmp(path, skip[i]))
			return 1;
	return 0;
}

static int omitted(const char *path)
{
	return !strcmp(path, "/test");
}

static void measure(const char *dir)
{
	DIR *d = opendir(dir);
	struct dirent *de;

	if (!d)
		return;
	while ((de = readdir(d))) {
		char path[1024];
		struct stat st;
		if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, ".."))
			continue;
		snprintf(path, sizeof(path), "%s/%s", strcmp(dir, "/") ? dir :
		    "", de->d_name);
		if (skipped(path) || omitted(path) || lstat(path, &st) < 0)
			continue;
		if (S_ISDIR(st.st_mode))
			measure(path);
		else if (S_ISREG(st.st_mode))
			total_bytes += st.st_size;
	}
	closedir(d);
}

/* Files with several names: copied once, then linked. */
struct linked {
	dev_t		dev;
	ino_t		ino;
	char		*path;		/* its copy in the target */
	struct linked	*next;
};
static struct linked *links;

static void copy_file(const char *from, const char *to, const struct stat *st)
{
	char buf[65536];
	int in, out;
	ssize_t n;

	if (st->st_nlink > 1) {
		for (struct linked *l = links; l; l = l->next)
			if (l->dev == st->st_dev && l->ino == st->st_ino) {
				if (link(l->path, to) < 0)
					fail("link %s: %s", to, strerror(errno));
				return;
			}
		struct linked *l = malloc(sizeof(*l));
		l->dev = st->st_dev;
		l->ino = st->st_ino;
		l->path = strdup(to);
		l->next = links;
		links = l;
	}
	if ((in = open(from, O_RDONLY)) < 0)
		fail("%s: %s", from, strerror(errno));
	if ((out = open(to, O_WRONLY | O_CREAT | O_TRUNC, 0600)) < 0)
		fail("%s: %s", to, strerror(errno));
	while ((n = read(in, buf, sizeof(buf))) > 0) {
		if (write(out, buf, n) != n)
			fail("writing %s: %s", to, strerror(errno));
		copied_bytes += n;
		if (total_bytes)
			progress((int)(copied_bytes * 100 / total_bytes));
	}
	if (n < 0)
		fail("reading %s: %s", from, strerror(errno));
	close(in);
	close(out);
}

/* Ownership, mode and times, as the original has them. */
static void copy_attributes(const char *to, const struct stat *st)
{
	struct timespec times[2] = { st->st_atim, st->st_mtim };

	lchown(to, st->st_uid, st->st_gid);
	if (!S_ISLNK(st->st_mode))
		chmod(to, st->st_mode & 07777);
	utimensat(AT_FDCWD, to, times, AT_SYMLINK_NOFOLLOW);
}

static void copy_tree(const char *dir)
{
	DIR *d = opendir(dir);
	struct dirent *de;

	if (!d)
		fail("%s: %s", dir, strerror(errno));
	while ((de = readdir(d))) {
		char from[1024], to[1100], target[1024];
		struct stat st;
		ssize_t n;

		if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, ".."))
			continue;
		snprintf(from, sizeof(from), "%s/%s", strcmp(dir, "/") ? dir :
		    "", de->d_name);
		snprintf(to, sizeof(to), "%s%s", TARGET, from);
		if (omitted(from) || lstat(from, &st) < 0)
			continue;
		if (skipped(from)) {
			mkdir(to, st.st_mode & 07777);
			continue;
		}
		switch (st.st_mode & S_IFMT) {
		case S_IFDIR:
			if (mkdir(to, 0700) < 0 && errno != EEXIST)
				fail("mkdir %s: %s", to, strerror(errno));
			copy_tree(from);
			break;
		case S_IFREG:
			copy_file(from, to, &st);
			break;
		case S_IFLNK:
			if ((n = readlink(from, target, sizeof(target) - 1)) < 0)
				fail("%s: %s", from, strerror(errno));
			target[n] = '\0';
			if (symlink(target, to) < 0)
				fail("symlink %s: %s", to, strerror(errno));
			break;
		case S_IFCHR:
		case S_IFBLK:
		case S_IFIFO:
			if (mknod(to, st.st_mode, st.st_rdev) < 0)
				fail("mknod %s: %s", to, strerror(errno));
			break;
		default:
			continue;	/* sockets belong to running programs */
		}
		copy_attributes(to, &st);
	}
	closedir(d);
}

/* ---------------------------------------------------------- GRUB, BIOS */

/* Offsets in boot.img and diskboot.img, from GRUB's i386/pc/boot.h. */
#define KERNEL_SECTOR	0x5c	/* 64-bit LBA of core.img */
#define BOOT_DRIVE	0x64	/* 0xff: the drive the BIOS booted */
#define DRIVE_CHECK	0x66	/* a jump to skip for hard disks */
#define PART_TABLE	0x1b8	/* disk signature and partition table */

static void install_bios(const char *disk, uint64_t core_lba,
    uint64_t room)
{
	size_t boot_len, core_len;
	uint8_t *boot = read_file(BOOTDIR "/boot.img", &boot_len);
	uint8_t *core = read_file(BOOTDIR "/core.img", &core_len);
	uint8_t mbr[SECTOR];
	uint64_t nsectors = (core_len + SECTOR - 1) / SECTOR;
	int fd;

	if (boot_len != SECTOR)
		fail("boot.img is not one sector");
	if (nsectors > room)
		fail("core.img does not fit the BIOS boot partition");
	if ((fd = open(disk, O_RDWR)) < 0)
		fail("%s: %s", disk, strerror(errno));

	/*
	 * diskboot.img, core.img's first sector, loads the rest from a list
	 * of extents at its end: one extent here, the sectors that follow.
	 */
	uint8_t *ext = core + SECTOR - 12;
	uint64_t start = core_lba + 1;
	uint16_t len = nsectors - 1;
	memcpy(ext, &start, 8);
	memcpy(ext + 8, &len, 2);
	core = realloc(core, nsectors * SECTOR);
	memset(core + core_len, 0, nsectors * SECTOR - core_len);
	if (pwrite(fd, core, nsectors * SECTOR, core_lba * SECTOR) !=
	    (ssize_t)(nsectors * SECTOR))
		fail("writing core.img: %s", strerror(errno));

	/* boot.img's code, with the disk's own partition table kept. */
	if (pread(fd, mbr, SECTOR, 0) != SECTOR)
		fail("reading the MBR: %s", strerror(errno));
	memcpy(boot + PART_TABLE, mbr + PART_TABLE, SECTOR - PART_TABLE);
	memcpy(boot + KERNEL_SECTOR, &core_lba, 8);
	boot[BOOT_DRIVE] = 0xff;
	boot[DRIVE_CHECK] = boot[DRIVE_CHECK + 1] = 0x90;
	if (pwrite(fd, boot, SECTOR, 0) != SECTOR)
		fail("writing the MBR: %s", strerror(errno));
	fsync(fd);
	close(fd);
	free(boot);
	free(core);
}

/* The start and length of partition n, from the GPT gpt wrote. */
static void gpt_extent(const char *disk, int n, uint64_t *first,
    uint64_t *count)
{
	uint8_t entry[128];
	int fd = open(disk, O_RDONLY);

	/* Entries start at LBA 2, 128 bytes each (as gpt writes them). */
	if (fd < 0 || pread(fd, entry, sizeof(entry), 2 * SECTOR +
	    (n - 1) * 128) != sizeof(entry))
		fail("cannot read the partition table");
	close(fd);
	uint64_t last;
	memcpy(first, entry + 32, 8);
	memcpy(&last, entry + 40, 8);
	*count = last - *first + 1;
}

static void gpt_partuuid(const char *disk, int n, char *out)
{
	uint8_t g[16];
	int fd = open(disk, O_RDONLY);

	if (fd < 0 || pread(fd, g, 16, 2 * SECTOR + (n - 1) * 128 + 16) != 16)
		fail("cannot read the partition table");
	close(fd);
	sprintf(out, "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-"
	    "%02x%02x%02x%02x%02x%02x", g[3], g[2], g[1], g[0], g[5], g[4],
	    g[7], g[6], g[8], g[9], g[10], g[11], g[12], g[13], g[14], g[15]);
}

/* ------------------------------------------------------------------ */

static void wait_for(const char *path)
{
	struct stat st;

	for (int i = 0; i < 50 && stat(path, &st) < 0; i++)
		usleep(100000);
	if (stat(path, &st) < 0)
		fail("%s did not appear", path);
}

int main(int argc, char **argv)
{
	const char *hostname = "kestrel";
	char disk[64], bios[80], esp[80], root[80], uuid[40], text[1024];
	int opt, yes = 0, fd;
	uint64_t size;

	while ((opt = getopt(argc, argv, "ymH:")) != -1) {
		switch (opt) {
		case 'y': yes = 1; break;
		case 'm': machine = yes = 1; break;
		case 'H': hostname = optarg; break;
		default: goto usage;
		}
	}
	if (optind != argc - 1)
		goto usage;
	snprintf(disk, sizeof(disk), "%s%s", strncmp(argv[optind], "/dev/",
	    5) ? "/dev/" : "", argv[optind]);
	if (getuid() != 0)
		fail("only root can install");
	if ((fd = open(disk, O_RDONLY)) < 0 ||
	    ioctl(fd, BLKGETSIZE64, &size) < 0)
		fail("%s is not a disk", disk);
	close(fd);
	if (size < MIN_SIZE)
		fail("%s is too small: 1 GiB at least", disk);
	if (access(BOOTDIR "/core.img", R_OK) < 0)
		fail("GRUB's images are missing from " BOOTDIR);
	if (!yes) {
		printf("Everything on %s (%llu MiB) will be erased. Continue? "
		    "[y/N] ", disk, (unsigned long long)(size >> 20));
		fflush(stdout);
		if (!fgets(text, sizeof(text), stdin) || (text[0] != 'y' &&
		    text[0] != 'Y'))
			return 1;
	}

	begin("Partitioning");
	run("gpt", "create", disk, "bios:1M", "efi:200M:EFI system",
	    "linux:rest:Kestrel", (char *)NULL);
	part_name(disk, 1, bios, sizeof(bios));
	part_name(disk, 2, esp, sizeof(esp));
	part_name(disk, 3, root, sizeof(root));
	wait_for(root);

	begin("Making file systems");
	run("mkfs.ext2", root, (char *)NULL);
	mkdir(TARGET, 0755);
	run("mount", "-t", "ext2", root, TARGET, (char *)NULL);

	begin("Copying the system");
	measure("/");
	copy_tree("/");
	progress(100);

	begin("Configuring");
	gpt_partuuid(disk, 3, uuid);
	snprintf(text, sizeof(text), "%s\n", hostname);
	write_file(TARGET "/etc/hostname", text);
	snprintf(text, sizeof(text),
	    "# device         mount point  type   options\n"
	    "PARTUUID=%s  /  ext2  rw  0  1\n", uuid);
	write_file(TARGET "/etc/fstab", text);

	begin("Installing the boot loader (BIOS)");
	mkdir(TARGET "/boot", 0755);
	mkdir(TARGET "/boot/grub", 0755);
	write_file(TARGET "/boot/grub/kestrel-installed",
	    "GRUB finds the root partition by this file.\n");
	snprintf(text, sizeof(text),
	    "set timeout=3\n"
	    "if [ \"$grub_platform\" = efi ]; then set gfxpayload=keep; fi\n"
	    "menuentry \"Kestrel\" {\n"
	    "\tmultiboot /boot/kernel.elf root=PARTUUID=%s\n"
	    "}\n"
	    "menuentry \"Kestrel (single user)\" {\n"
	    "\tmultiboot /boot/kernel.elf root=PARTUUID=%s init=/bin/sh\n"
	    "}\n", uuid, uuid);
	write_file(TARGET "/boot/grub/grub.cfg", text);
	if (access(TARGET "/boot/kernel.elf", R_OK) < 0)
		fail("the kernel is not in /boot/kernel.elf");
	uint64_t core_lba, room;
	gpt_extent(disk, 1, &core_lba, &room);
	install_bios(disk, core_lba, room);

	begin("Installing the boot loader (UEFI)");
	run("rm", "-rf", "/tmp/esp", (char *)NULL);
	mkdir("/tmp/esp", 0755);
	mkdir("/tmp/esp/EFI", 0755);
	mkdir("/tmp/esp/EFI/BOOT", 0755);
	if (access(BOOTDIR "/bootx64.efi", R_OK) == 0)
		run("cp", BOOTDIR "/bootx64.efi", "/tmp/esp/EFI/BOOT/BOOTX64.EFI",
		    (char *)NULL);
	if (access(BOOTDIR "/bootia32.efi", R_OK) == 0)
		run("cp", BOOTDIR "/bootia32.efi",
		    "/tmp/esp/EFI/BOOT/BOOTIA32.EFI", (char *)NULL);
	run("mkfs.fat", "-n", "EFI", "-d", "/tmp/esp", esp, (char *)NULL);

	begin("Finishing");
	sync();
	run("umount", TARGET, (char *)NULL);
	if (machine)
		printf("done\n");
	else
		printf("Kestrel is installed on %s.  Remove the installation "
		    "medium and restart.\n", disk);
	return 0;

usage:
	fprintf(stderr, "usage: kestrel-install [-y] [-m] [-H HOSTNAME] DISK\n");
	return 2;
}
