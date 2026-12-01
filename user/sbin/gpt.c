/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * gpt: show or write a GUID partition table.
 *
 *     gpt show DISK
 *     gpt create DISK TYPE:SIZE[:NAME] ...
 *
 * create replaces whatever partition table DISK had with a new GPT (and
 * the protective MBR in front of it) holding the partitions given, in
 * order, each aligned to 1 MiB.  TYPE is bios (a BIOS boot partition,
 * where GRUB keeps its core image), efi (an EFI system partition) or
 * linux (a Linux file system, as ext2 volumes are typed); SIZE is a
 * number with K, M or G, or "rest" for the remaining space.  Then the
 * kernel is asked to read the new table, so /dev shows the partitions.
 */
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#define SECTOR		512
#define NENTRIES	128
#define ENTRY_SIZE	128
#define ENTRY_SECTORS	(NENTRIES * ENTRY_SIZE / SECTOR)	/* 32 */
#define ALIGN		2048		/* sectors: 1 MiB */

#define BLKRRPART	0x125f
#define BLKGETSIZE64	0x80041272

struct header {
	char		signature[8];
	uint32_t	revision, size, crc, reserved;
	uint64_t	my_lba, alternate_lba, first_usable, last_usable;
	uint8_t		disk_guid[16];
	uint64_t	entries_lba;
	uint32_t	nentries, entry_size, entries_crc;
} __attribute__((packed));

struct entry {
	uint8_t		type[16], guid[16];
	uint64_t	first, last, attributes;
	uint16_t	name[36];
} __attribute__((packed));

static const struct {
	const char	*name;
	const char	*guid;
} types[] = {
	{ "bios",  "21686148-6449-6E6F-744E-656564454649" },
	{ "efi",   "C12A7328-F81F-11D2-BA4B-00A0C93EC93B" },
	{ "linux", "0FC63DAF-8483-4772-8E79-3D69D8477DE4" },
	{ "swap",  "0657FD6D-A4AB-43C4-84E5-0933C84B4F4F" },
};

static const char *prog = "gpt";

static void die(const char *msg)
{
	fprintf(stderr, "%s: %s\n", prog, msg);
	exit(1);
}

/* CRC-32 (IEEE 802.3), as the GPT header and entry array use. */
static uint32_t crc32(const void *data, size_t n)
{
	const uint8_t *p = data;
	uint32_t crc = 0xffffffff;

	while (n--) {
		crc ^= *p++;
		for (int i = 0; i < 8; i++)
			crc = (crc >> 1) ^ (0xedb88320 & -(crc & 1));
	}
	return ~crc;
}

/* A GUID in text form to its mixed-endian bytes. */
static void parse_guid(const char *s, uint8_t g[16])
{
	unsigned v[16];

	sscanf(s, "%2x%2x%2x%2x-%2x%2x-%2x%2x-%2x%2x-%2x%2x%2x%2x%2x%2x",
	    &v[3], &v[2], &v[1], &v[0], &v[5], &v[4], &v[7], &v[6],
	    &v[8], &v[9], &v[10], &v[11], &v[12], &v[13], &v[14], &v[15]);
	for (int i = 0; i < 16; i++)
		g[i] = v[i];
}

static void format_guid(const uint8_t g[16], char *out)
{
	sprintf(out, "%02X%02X%02X%02X-%02X%02X-%02X%02X-%02X%02X-"
	    "%02X%02X%02X%02X%02X%02X", g[3], g[2], g[1], g[0], g[5], g[4],
	    g[7], g[6], g[8], g[9], g[10], g[11], g[12], g[13], g[14], g[15]);
}

/* A random (version 4) GUID. */
static void random_guid(uint8_t g[16])
{
	int fd = open("/dev/urandom", O_RDONLY);

	if (fd < 0 || read(fd, g, 16) != 16)
		die("cannot read /dev/urandom");
	close(fd);
	g[7] = (g[7] & 0x0f) | 0x40;
	g[8] = (g[8] & 0x3f) | 0x80;
}

static uint64_t disk_sectors(int fd)
{
	uint64_t bytes;

	if (ioctl(fd, BLKGETSIZE64, &bytes) < 0) {
		off_t end = lseek(fd, 0, SEEK_END);	/* an image file */
		if (end < 0)
			die("cannot tell the size of the disk");
		bytes = end;
	}
	return bytes / SECTOR;
}

static void io(int fd, uint64_t lba, void *buf, size_t n, int write)
{
	ssize_t r;

	if (lseek(fd, (off_t)(lba * SECTOR), SEEK_SET) < 0)
		die(strerror(errno));
	r = write ? pwrite(fd, buf, n, lba * SECTOR) :
	    pread(fd, buf, n, lba * SECTOR);
	if (r != (ssize_t)n)
		die(r < 0 ? strerror(errno) : "short transfer");
}

static uint64_t parse_size(const char *s)
{
	char *end;
	uint64_t n = strtoull(s, &end, 10);

	switch (*end) {
	case 'K': case 'k': n <<= 10; break;
	case 'M': case 'm': n <<= 20; break;
	case 'G': case 'g': n <<= 30; break;
	case '\0': break;
	default: die("bad size");
	}
	return n / SECTOR;
}

static int show(const char *disk)
{
	int fd = open(disk, O_RDONLY);
	struct header h;
	char buf[SECTOR], guid[40];

	if (fd < 0)
		die(strerror(errno));
	io(fd, 1, buf, SECTOR, 0);
	memcpy(&h, buf, sizeof(h));
	if (memcmp(h.signature, "EFI PART", 8) != 0) {
		printf("%s: no GPT\n", disk);
		return 1;
	}
	format_guid(h.disk_guid, guid);
	printf("%s: GPT, disk %s, %llu sectors\n", disk, guid,
	    (unsigned long long)disk_sectors(fd));
	for (uint32_t i = 0; i < h.nentries; i++) {
		struct entry e;
		uint64_t byte = (uint64_t)i * h.entry_size;
		io(fd, h.entries_lba + byte / SECTOR, buf, SECTOR, 0);
		memcpy(&e, buf + byte % SECTOR, sizeof(e));
		static const uint8_t zero[16];
		if (!memcmp(e.type, zero, 16))
			continue;
		const char *type = "?";
		for (size_t t = 0; t < sizeof(types) / sizeof(types[0]); t++) {
			uint8_t g[16];
			parse_guid(types[t].guid, g);
			if (!memcmp(g, e.type, 16))
				type = types[t].name;
		}
		char name[37];
		for (int c = 0; c < 36; c++)
			name[c] = e.name[c] < 128 ? e.name[c] : '?';
		name[36] = '\0';
		printf("%3u  %10llu %10llu  %6llu MiB  %-6s %s\n", i + 1,
		    (unsigned long long)e.first, (unsigned long long)e.last,
		    (unsigned long long)((e.last - e.first + 1) / 2048), type,
		    name);
	}
	close(fd);
	return 0;
}

static int create(const char *disk, int n, char **specs)
{
	int fd = open(disk, O_RDWR);
	uint64_t total, first_usable, last_usable, next;
	struct entry *entries;
	struct header h;
	char sector[SECTOR];

	if (fd < 0)
		die(strerror(errno));
	total = disk_sectors(fd);
	first_usable = 2 + ENTRY_SECTORS;
	last_usable = total - 2 - ENTRY_SECTORS;
	if (total < 4 * ALIGN)
		die("disk too small");
	if (n > NENTRIES)
		die("too many partitions");

	entries = calloc(NENTRIES, sizeof(*entries));
	next = ALIGN;
	for (int i = 0; i < n; i++) {
		char *spec = strdup(specs[i]);
		char *type = strtok(spec, ":"), *size = strtok(NULL, ":");
		char *name = strtok(NULL, "");
		size_t t;
		uint64_t count;

		if (!type || !size)
			die("partitions are TYPE:SIZE[:NAME]");
		for (t = 0; t < sizeof(types) / sizeof(types[0]); t++)
			if (!strcmp(types[t].name, type))
				break;
		if (t == sizeof(types) / sizeof(types[0]))
			die("type must be bios, efi, linux or swap");
		count = strcmp(size, "rest") ? parse_size(size) :
		    last_usable + 1 - next;
		count -= count % 8;	/* whole 4 KiB blocks */
		if (count == 0 || next + count - 1 > last_usable)
			die("the partitions do not fit");

		parse_guid(types[t].guid, entries[i].type);
		random_guid(entries[i].guid);
		entries[i].first = next;
		entries[i].last = next + count - 1;
		for (int c = 0; name && name[c] && c < 36; c++)
			entries[i].name[c] = (unsigned char)name[c];
		next = (next + count + ALIGN - 1) / ALIGN * ALIGN;
		free(spec);
	}

	/* The protective MBR: one partition of type 0xee over the disk. */
	memset(sector, 0, sizeof(sector));
	uint8_t *mbr = (uint8_t *)sector + 446;
	mbr[4] = 0xee;
	mbr[2] = 0x02;		/* CHS 0/0/2 */
	mbr[5] = mbr[6] = mbr[7] = 0xff;
	uint32_t lba1 = 1, count = total - 1 > 0xffffffff ? 0xffffffff :
	    total - 1;
	memcpy(mbr + 8, &lba1, 4);
	memcpy(mbr + 12, &count, 4);
	sector[510] = 0x55;
	sector[511] = (char)0xaa;
	io(fd, 0, sector, SECTOR, 1);

	/* Primary header and entries at the start, backups at the end. */
	memset(&h, 0, sizeof(h));
	memcpy(h.signature, "EFI PART", 8);
	h.revision = 0x00010000;
	h.size = sizeof(h);
	h.first_usable = first_usable;
	h.last_usable = last_usable;
	random_guid(h.disk_guid);
	h.nentries = NENTRIES;
	h.entry_size = ENTRY_SIZE;
	h.entries_crc = crc32(entries, NENTRIES * ENTRY_SIZE);

	for (int backup = 0; backup < 2; backup++) {
		h.my_lba = backup ? total - 1 : 1;
		h.alternate_lba = backup ? 1 : total - 1;
		h.entries_lba = backup ? total - 1 - ENTRY_SECTORS : 2;
		h.crc = 0;
		h.crc = crc32(&h, sizeof(h));
		io(fd, h.entries_lba, entries, NENTRIES * ENTRY_SIZE, 1);
		memset(sector, 0, sizeof(sector));
		memcpy(sector, &h, sizeof(h));
		io(fd, h.my_lba, sector, SECTOR, 1);
	}
	fsync(fd);
	if (ioctl(fd, BLKRRPART) < 0 && errno != ENOTTY)
		fprintf(stderr, "%s: the kernel did not reread the table: %s\n",
		    prog, strerror(errno));
	close(fd);
	free(entries);
	return 0;
}

int main(int argc, char **argv)
{
	if (argc >= 3 && !strcmp(argv[1], "show"))
		return show(argv[2]);
	if (argc >= 4 && !strcmp(argv[1], "create"))
		return create(argv[2], argc - 3, argv + 3);
	fprintf(stderr, "usage: gpt show DISK\n"
	    "       gpt create DISK TYPE:SIZE[:NAME] ...\n"
	    "       (TYPE is bios, efi, linux or swap; SIZE as 1M, 512M, 8G "
	    "or rest)\n");
	return 2;
}
