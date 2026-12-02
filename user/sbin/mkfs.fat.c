/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * mkfs.fat: make a FAT file system, as UEFI firmware reads its system
 * partition from.
 *
 *     mkfs.fat [-n LABEL] [-d DIR] DEVICE
 *
 * -d copies the tree under DIR into the new file system, as an installer
 * fills an EFI system partition.  Names must fit the 8.3 form (they are
 * stored in capitals); there are no long names.
 *
 * Volumes of 512 MiB and over (and any too big for FAT16) get FAT32, the
 * type the UEFI specification asks of system partitions; smaller ones
 * FAT16, as FAT32 needs at least 65525 clusters.  Cluster sizes follow
 * the table Microsoft's FAT specification gives, so other systems and
 * firmware read the result without surprise.
 */
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define SECTOR		512
#define BLKGETSIZE64	0x80041272

static void die(const char *msg)
{
	fprintf(stderr, "mkfs.fat: %s\n", msg);
	exit(1);
}

static void put16(uint8_t *p, uint16_t v)
{
	p[0] = v;
	p[1] = v >> 8;
}

static void put32(uint8_t *p, uint32_t v)
{
	put16(p, v);
	put16(p + 2, v >> 16);
}

static void write_at(int fd, uint64_t sector, const void *buf, size_t n)
{
	if (pwrite(fd, buf, n, (off_t)(sector * SECTOR)) != (ssize_t)n)
		die(strerror(errno));
}

/* -------------------------------------------- filling it from a tree */

/*
 * The volume is empty, so files and directories take clusters in order
 * from the first free one; the FAT is built in memory and written at the
 * end.
 */
static struct {
	int		fd, fat32;
	unsigned	spc;		/* sectors per cluster */
	uint64_t	data_start;	/* sector of cluster 2 */
	uint32_t	clusters, next;
	uint32_t	*fat;
} vol;

static uint32_t eoc(void)
{
	return vol.fat32 ? 0x0fffffff : 0xffff;
}

static uint64_t cluster_sector(uint32_t c)
{
	return vol.data_start + (uint64_t)(c - 2) * vol.spc;
}

/* A chain of n clusters (at least one); returns the first. */
static uint32_t alloc_chain(uint32_t n)
{
	uint32_t first = vol.next;

	if (n == 0)
		n = 1;
	if (vol.next + n > vol.clusters + 2)
		die("the tree does not fit");
	for (uint32_t i = 0; i < n; i++)
		vol.fat[vol.next + i] = i + 1 < n ? vol.next + i + 1 : eoc();
	vol.next += n;
	return first;
}

/* "grub.cfg" to "GRUB    CFG"; refuses names that are not 8.3. */
static void short_name(const char *name, uint8_t out[11])
{
	const char *dot = strrchr(name, '.');
	size_t base = dot ? (size_t)(dot - name) : strlen(name);
	size_t ext = dot ? strlen(dot + 1) : 0;

	if (base == 0 || base > 8 || ext > 3)
		die("names must be in 8.3 form");
	memset(out, ' ', 11);
	for (size_t i = 0; i < base; i++)
		out[i] = name[i] >= 'a' && name[i] <= 'z' ? name[i] - 32 :
		    name[i];
	for (size_t i = 0; i < ext; i++)
		out[8 + i] = dot[1 + i] >= 'a' && dot[1 + i] <= 'z' ?
		    dot[1 + i] - 32 : dot[1 + i];
}

/* Now, as FAT stores times: two-second resolution, years from 1980. */
static void fat_time(uint16_t *date, uint16_t *time_of_day)
{
	time_t now = time(NULL);
	struct tm *tm = gmtime(&now);

	*date = (tm->tm_year - 80) << 9 | (tm->tm_mon + 1) << 5 | tm->tm_mday;
	*time_of_day = tm->tm_hour << 11 | tm->tm_min << 5 | tm->tm_sec / 2;
}

static void dir_entry(uint8_t *e, const uint8_t name[11], int dir,
    uint32_t cluster, uint32_t size)
{
	uint16_t date, tod;

	memset(e, 0, 32);
	memcpy(e, name, 11);
	e[11] = dir ? 0x10 : 0x20;
	fat_time(&date, &tod);
	put16(e + 14, tod);		/* created */
	put16(e + 16, date);
	put16(e + 18, date);		/* accessed */
	put16(e + 22, tod);		/* modified */
	put16(e + 24, date);
	put16(e + 20, cluster >> 16);
	put16(e + 26, cluster & 0xffff);
	put32(e + 28, size);
}

/*
 * Write the directory at path, whose cluster is self, into buf of size
 * bytes, and everything under it.  The root has no "." and "..", and a
 * ".." that leads to the root says cluster 0, as the specification asks.
 */
static void copy_dir(const char *path, int root, uint32_t self,
    uint32_t parent, uint8_t *buf, size_t size)
{
	size_t used = 0;
	DIR *d = opendir(path);
	struct dirent *de;

	if (!d)
		die(strerror(errno));
	memset(buf, 0, size);
	if (!root) {
		static const uint8_t dot[11] = ".          ",
		    dotdot[11] = "..         ";
		dir_entry(buf, dot, 1, self, 0);
		dir_entry(buf + 32, dotdot, 1, parent, 0);
		used = 64;
	}
	while ((de = readdir(d))) {
		char sub[1024];
		struct stat st;
		uint8_t name[11];

		if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, ".."))
			continue;
		snprintf(sub, sizeof(sub), "%s/%s", path, de->d_name);
		if (stat(sub, &st) < 0)
			die(strerror(errno));
		if (used + 32 > size)
			die("a directory has too many entries");
		short_name(de->d_name, name);
		uint32_t bytes = vol.spc * SECTOR;
		if (S_ISDIR(st.st_mode)) {
			uint32_t c = alloc_chain(1);
			uint8_t *sub_buf = malloc(bytes);
			dir_entry(buf + used, name, 1, c, 0);
			copy_dir(sub, 0, c, root ? 0 : self, sub_buf, bytes);
			write_at(vol.fd, cluster_sector(c), sub_buf, bytes);
			free(sub_buf);
		} else if (S_ISREG(st.st_mode)) {
			uint32_t n = (st.st_size + bytes - 1) / bytes;
			uint32_t c = st.st_size ? alloc_chain(n) : 0;
			int in = open(sub, O_RDONLY);
			uint8_t *data = calloc(n ? n : 1, bytes);
			if (in < 0 || read(in, data, st.st_size) != st.st_size)
				die(strerror(errno));
			close(in);
			if (n)
				write_at(vol.fd, cluster_sector(c), data,
				    (size_t)n * bytes);
			free(data);
			dir_entry(buf + used, name, 0, c, st.st_size);
		}
		used += 32;
	}
	closedir(d);
}

/* Sectors per cluster for a volume of this many sectors (FAT spec). */
static unsigned cluster_size(uint64_t sectors, int fat32)
{
	if (!fat32)
		return sectors <= 32680 ? 2 : sectors <= 262144 ? 4 :
		    sectors <= 524288 ? 8 : sectors <= 1048576 ? 16 : 32;
	return sectors <= 16777216 ? 8 : sectors <= 33554432 ? 16 :
	    sectors <= 67108864 ? 32 : 64;
}

int main(int argc, char **argv)
{
	const char *label = "NO NAME", *tree = NULL;
	int opt, fd, fat32;
	uint64_t total, bytes;

	while ((opt = getopt(argc, argv, "n:d:")) != -1) {
		if (opt == 'n')
			label = optarg;
		else if (opt == 'd')
			tree = optarg;
		else
			goto usage;
	}
	if (optind != argc - 1)
		goto usage;
	if ((fd = open(argv[optind], O_RDWR)) < 0)
		die(strerror(errno));
	if (ioctl(fd, BLKGETSIZE64, &bytes) < 0)
		bytes = lseek(fd, 0, SEEK_END);
	total = bytes / SECTOR;
	if (total < 8192)
		die("volume too small (4 MiB at least)");
	if (total > 0xffffffffULL)
		total = 0xffffffffULL;

	fat32 = total >= 1048576;	/* 512 MiB */
	unsigned spc = cluster_size(total, fat32);
	unsigned reserved = fat32 ? 32 : 1;
	unsigned root_entries = fat32 ? 0 : 512;
	unsigned root_sectors = root_entries * 32 / SECTOR;
	/* FAT size: solve for the clusters the rest of the volume holds. */
	uint64_t data_guess = total - reserved - root_sectors;
	unsigned per_sector = SECTOR / (fat32 ? 4 : 2);
	uint32_t fat_sectors = (data_guess / spc + 2 + per_sector - 1) /
	    per_sector;
	uint64_t data_start = reserved + 2 * fat_sectors + root_sectors;
	uint32_t clusters = (total - data_start) / spc;
	if (!fat32 && clusters >= 65525) {
		fat32 = 1;		/* too big for FAT16 after all */
		spc = 1;
		reserved = 32;
		root_entries = root_sectors = 0;
		per_sector = SECTOR / 4;
		fat_sectors = ((total - reserved) / spc + 2 + per_sector - 1) /
		    per_sector;
		data_start = reserved + 2 * fat_sectors;
		clusters = (total - data_start) / spc;
	}
	if (fat32 && clusters < 65525)
		die("volume too small for its cluster size");

	uint8_t bs[SECTOR] = { 0xeb, 0x58, 0x90 };
	memcpy(bs + 3, "KESTREL ", 8);
	put16(bs + 11, SECTOR);
	bs[13] = spc;
	put16(bs + 14, reserved);
	bs[16] = 2;				/* FATs */
	put16(bs + 17, root_entries);
	if (total < 65536)
		put16(bs + 19, total);
	else
		put32(bs + 32, total);
	bs[21] = 0xf8;				/* fixed disk */
	put16(bs + 24, 63);			/* sectors per track */
	put16(bs + 26, 255);			/* heads */
	uint32_t serial = (uint32_t)time(NULL) ^ (uint32_t)getpid() << 16;
	char name[11];
	memset(name, ' ', 11);
	memcpy(name, label, strlen(label) < 11 ? strlen(label) : 11);
	uint8_t *ext = bs + (fat32 ? 64 : 36);
	if (fat32) {
		put32(bs + 36, fat_sectors);
		put32(bs + 44, 2);		/* root directory cluster */
		put16(bs + 48, 1);		/* FSInfo sector */
		put16(bs + 50, 6);		/* backup boot sector */
	} else {
		put16(bs + 22, fat_sectors);
	}
	ext[0] = 0x80;				/* drive number */
	ext[2] = 0x29;				/* extended signature */
	put32(ext + 3, serial);
	memcpy(ext + 7, name, 11);
	memcpy(ext + 18, fat32 ? "FAT32   " : "FAT16   ", 8);
	bs[510] = 0x55;
	bs[511] = 0xaa;

	/* Zero the reserved area, the FATs and the root directory. */
	uint8_t *zero = calloc(1, 64 * SECTOR);
	uint64_t clear = data_start + (fat32 ? spc : 0);
	for (uint64_t s = 0; s < clear; s += 64)
		write_at(fd, s, zero, (clear - s < 64 ? clear - s : 64) *
		    SECTOR);

	write_at(fd, 0, bs, SECTOR);
	if (fat32) {
		uint8_t info[SECTOR] = { 0 };
		put32(info, 0x41615252);
		put32(info + 484, 0x61417272);
		put32(info + 488, clusters - 1);	/* free clusters */
		put32(info + 492, 3);			/* next free */
		info[510] = 0x55;
		info[511] = 0xaa;
		write_at(fd, 1, info, SECTOR);
		write_at(fd, 6, bs, SECTOR);
		write_at(fd, 7, info, SECTOR);
	}

	/* The first FAT entries: media byte, end of chain, root's chain. */
	uint8_t fat[SECTOR] = { 0 };
	if (fat32) {
		put32(fat, 0x0ffffff8);
		put32(fat + 4, 0x0fffffff);
		put32(fat + 8, 0x0fffffff);	/* root directory */
	} else {
		put16(fat, 0xfff8);
		put16(fat + 2, 0xffff);
	}
	for (int i = 0; i < 2; i++)
		write_at(fd, reserved + i * fat_sectors, fat, SECTOR);

	/* The root directory: a volume label entry, then the tree, if any. */
	uint64_t root = reserved + 2 * fat_sectors;
	size_t root_bytes = fat32 ? spc * SECTOR : root_sectors * SECTOR;
	uint8_t *rootbuf = calloc(1, root_bytes);
	if (tree) {
		vol.fd = fd;
		vol.fat32 = fat32;
		vol.spc = spc;
		vol.data_start = data_start;
		vol.clusters = clusters;
		vol.next = fat32 ? 3 : 2;
		vol.fat = calloc(clusters + 2, sizeof(uint32_t));
		/* Leave room for the label entry first. */
		copy_dir(tree, 1, 0, 0, rootbuf + 32, root_bytes - 32);
	}
	memcpy(rootbuf, name, 11);
	rootbuf[11] = 0x08;
	write_at(fd, fat32 ? data_start : root, rootbuf, root_bytes);
	free(rootbuf);

	if (tree) {
		/* Both FATs, entry by entry after the first two. */
		size_t entry = fat32 ? 4 : 2;
		uint8_t *table = calloc(fat_sectors, SECTOR);
		memcpy(table, fat, 3 * entry);
		for (uint32_t c = fat32 ? 3 : 2; c < vol.next; c++) {
			if (fat32)
				put32(table + c * 4, vol.fat[c]);
			else
				put16(table + c * 2, vol.fat[c]);
		}
		for (int i = 0; i < 2; i++)
			write_at(fd, reserved + i * fat_sectors, table,
			    (size_t)fat_sectors * SECTOR);
		if (fat32) {
			uint8_t info[SECTOR];
			if (pread(fd, info, SECTOR, SECTOR) == SECTOR) {
				put32(info + 488, clusters - (vol.next - 2));
				put32(info + 492, vol.next);
				write_at(fd, 1, info, SECTOR);
				write_at(fd, 7, info, SECTOR);
			}
		}
		free(table);
	}

	fsync(fd);
	close(fd);
	printf("%s: FAT%d, %u clusters of %u bytes\n", argv[optind],
	    fat32 ? 32 : 16, clusters, spc * SECTOR);
	return 0;

usage:
	fprintf(stderr, "usage: mkfs.fat [-n LABEL] [-d DIR] DEVICE\n");
	return 2;
}
