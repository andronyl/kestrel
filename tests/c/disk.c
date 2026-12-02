/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * Disk drivers and the block layer, on scratch disks the test harness
 * attaches (tools/systest.py puts one on each kind of controller).  A
 * scratch disk says so in its first sector, along with how many of them
 * there are; other disks are left alone, so this is safe to run on a
 * machine with real ones, where it checks nothing.
 *
 * Each scratch disk is SECTORS sectors long, with two partitions and
 * markers at the start of the first and in the last sector.
 */
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include "test.h"

#define MAGIC		"KESTREL-SCRATCH-DISK "
#define SECTORS		32775LL		/* an odd number, 16 MiB and a bit */
#define P1_START	2048LL
#define P1_SIZE		14336LL
#define P2_START	16384LL
#define P2_SIZE		(SECTORS - P2_START)
#define BLKGETSIZE64	0x80041272

static long long size_of(const char *dev)
{
	char path[64];
	unsigned long long bytes = 0;
	int fd;

	snprintf(path, sizeof(path), "/dev/%s", dev);
	if ((fd = open(path, O_RDONLY)) < 0)
		return -1;
	if (ioctl(fd, BLKGETSIZE64, &bytes) < 0)
		bytes = 0;
	close(fd);
	return bytes;
}

/* The #blocks column of /proc/partitions for name, or -1. */
static long long proc_blocks(const char *name)
{
	FILE *f = fopen("/proc/partitions", "r");
	char line[128], n[32];
	unsigned major, minor;
	long long blocks, found = -1;

	if (!f)
		return -1;
	while (fgets(line, sizeof(line), f))
		if (sscanf(line, "%u %u %lld %31s", &major, &minor, &blocks,
		    n) == 4 && strcmp(n, name) == 0)
			found = blocks;
	fclose(f);
	return found;
}

static void fill(unsigned char *p, size_t n, unsigned seed)
{
	for (size_t i = 0; i < n; i++) {
		seed = seed * 1103515245 + 12345;
		p[i] = seed >> 16;
	}
}

static void test_disk(const char *name, const char *model)
{
	char path[64], part[40], buf[1024];
	int fd;

	CHECK(model[0] != '\0', "%s: model \"%s\"", name, model);
	CHECK(size_of(name) == SECTORS * 512, "%s: BLKGETSIZE64", name);
	CHECK(proc_blocks(name) == SECTORS / 2,
	    "%s: size in /proc/partitions", name);

	/* Partitions: sda1, or nvme0n1p1 after a name ending in a digit. */
	const char *sep = strchr("0123456789", name[strlen(name) - 1]) ?
	    "p" : "";
	snprintf(part, sizeof(part), "%s%s1", name, sep);
	CHECK(size_of(part) == P1_SIZE * 512 &&
	    proc_blocks(part) == P1_SIZE / 2, "%s: first partition", part);
	snprintf(path, sizeof(path), "/dev/%s", part);
	fd = open(path, O_RDONLY);
	CHECK(fd >= 0 && read(fd, buf, 512) == 512 &&
	    strcmp(buf, "PART1START") == 0,
	    "%s: reads from its start on the disk", part);
	close(fd);
	snprintf(part, sizeof(part), "%s%s2", name, sep);
	CHECK(size_of(part) == P2_SIZE * 512 &&
	    proc_blocks(part) == P2_SIZE / 2, "%s: second partition", part);

	snprintf(path, sizeof(path), "/dev/%s", name);
	fd = open(path, O_RDWR);
	CHECK(fd >= 0, "open %s", path);
	off_t last = (SECTORS - 1) * 512;
	CHECK(pread(fd, buf, 1024, last) == 512 &&
	    strcmp(buf, "LASTSECTOR") == 0, "%s: the last sector", name);
	CHECK(pread(fd, buf, 512, SECTORS * 512) == 0,
	    "%s: reading at the end gives 0", name);
	CHECK(pwrite(fd, buf, 512, SECTORS * 512) < 0 && errno == ENOSPC,
	    "%s: writing at the end: ENOSPC", name);
	memset(buf, 0, 512);
	strcpy(buf, "LASTSECTOR, rewritten");
	CHECK(pwrite(fd, buf, 512, last) == 512 &&
	    pread(fd, buf + 512, 512, last) == 512 &&
	    memcmp(buf, buf + 512, 512) == 0,
	    "%s: write and read back the last sector", name);

	/*
	 * A megabyte and a bit, from an odd byte offset on the disk and an
	 * odd address in memory: partial sectors at both ends, and DMA
	 * transfers that start part way into pages and cross many.
	 */
	size_t len = (1 << 20) + 3 * 512 + 100;
	off_t at = 4096 * 512 + 300;
	unsigned char *out = malloc(len + 1), *in = malloc(len + 1);
	fill(out + 1, len, (unsigned)name[2]);
	memset(in, 0, len + 1);
	CHECK(pwrite(fd, out + 1, len, at) == (ssize_t)len,
	    "%s: write %zu bytes at byte %lld", name, len, (long long)at);
	CHECK(pread(fd, in + 1, len, at) == (ssize_t)len &&
	    memcmp(in + 1, out + 1, len) == 0, "%s: read them back", name);
	free(out);
	free(in);

	/* The second partition is a window on the disk. */
	snprintf(path, sizeof(path), "/dev/%s", part);
	int pfd = open(path, O_RDWR);
	memset(buf, 0, 512);
	snprintf(buf, 512, "through %s", part);
	CHECK(pfd >= 0 && pwrite(pfd, buf, 512, 512) == 512 &&
	    pread(fd, buf + 512, 512, (P2_START + 1) * 512) == 512 &&
	    memcmp(buf, buf + 512, 512) == 0,
	    "%s: a write lands at its place on the disk", part);
	close(pfd);

	/* For the harness to find in the image afterwards. */
	memset(buf, 0, 512);
	snprintf(buf, 512, "KESTREL WROTE %s", name);
	CHECK(pwrite(fd, buf, 512, 100 * 512) == 512, "%s: write a marker",
	    name);
	close(fd);
}

int main(void)
{
	FILE *f = fopen("/proc/disks", "r");
	char line[128], buf[512];
	int found = 0, expected = -1;

	CHECK(f != NULL, "/proc/disks exists");
	FILE *pf = fopen("/proc/partitions", "r");
	CHECK(pf && fgets(line, sizeof(line), pf) &&
	    strcmp(line, "major minor  #blocks  name\n") == 0,
	    "/proc/partitions starts with Linux's header");
	if (pf)
		fclose(pf);
	while (f && fgets(line, sizeof(line), f)) {
		char path[64], *model;
		int fd;

		line[strcspn(line, "\n")] = '\0';
		model = strchr(line, ' ');
		if (!model)
			continue;
		*model++ = '\0';
		snprintf(path, sizeof(path), "/dev/%s", line);
		if ((fd = open(path, O_RDONLY)) < 0)
			continue;
		if (read(fd, buf, sizeof(buf)) == sizeof(buf) &&
		    strncmp(buf, MAGIC, strlen(MAGIC)) == 0) {
			expected = atoi(buf + strlen(MAGIC));
			found++;
			close(fd);
			test_disk(line, model);
			continue;
		}
		close(fd);
	}
	if (f)
		fclose(f);
	if (expected < 0)
		printf("# no scratch disks: nothing to test\n");
	else
		CHECK(found == expected, "found all %d scratch disks (%d)",
		    expected, found);
	return DONE();
}
