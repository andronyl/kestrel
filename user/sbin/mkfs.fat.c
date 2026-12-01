/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * mkfs.fat: make a FAT file system, as UEFI firmware reads its system
 * partition from.
 *
 *     mkfs.fat [-n LABEL] DEVICE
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
#include <sys/ioctl.h>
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
	const char *label = "NO NAME";
	int opt, fd, fat32;
	uint64_t total, bytes;

	while ((opt = getopt(argc, argv, "n:")) != -1) {
		if (opt == 'n')
			label = optarg;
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

	/* A volume label entry at the start of the root directory. */
	uint8_t dirent[32] = { 0 };
	memcpy(dirent, name, 11);
	dirent[11] = 0x08;
	write_at(fd, reserved + 2 * fat_sectors, dirent, sizeof(dirent));

	fsync(fd);
	close(fd);
	printf("%s: FAT%d, %u clusters of %u bytes\n", argv[optind],
	    fat32 ? 32 : 16, clusters, spc * SECTOR);
	return 0;

usage:
	fprintf(stderr, "usage: mkfs.fat [-n LABEL] DEVICE\n");
	return 2;
}
