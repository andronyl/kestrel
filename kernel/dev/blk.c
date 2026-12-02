/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * The block layer: disks and their partitions, the /dev nodes that name
 * them, and reading and writing them by the byte through those nodes.
 *
 * A disk driver registers a struct blkdev that can transfer whole
 * sectors.  Registration reads the partition table (GPT, or an MBR with
 * its extended partitions) and registers each partition as a blkdev of
 * its own, a window on the disk.  Device numbers are major 8 with minors
 * in registration order; names follow Linux (sda, sda1, nvme0n1p1).
 *
 * There is no request queue: transfers happen at once, in the caller.
 */
#include <blk.h>
#include <mm.h>
#include <proc.h>
#include <vfs.h>
#include <x86.h>

#include <abi/errno.h>
#include <abi/fcntl.h>

#define BLK_MAJOR	8

static struct blkdev *devices;
static unsigned next_minor;

/* About a microsecond per write to the POST diagnostic port. */
void udelay(unsigned us)
{
	while (us--)
		outb(0x80, 0);
}

struct blkdev *blk_list(void)
{
	return devices;
}

struct blkdev *blk_find(const char *name)
{
	for (struct blkdev *d = devices; d; d = d->next)
		if (strcmp(d->name, name) == 0)
			return d;
	return NULL;
}

struct blkdev *blk_lookup(const char *spec)
{
	if (strncmp(spec, "PARTUUID=", 9) == 0) {
		for (struct blkdev *d = devices; d; d = d->next)
			if (d->partuuid[0] && strcasecmp(d->partuuid,
			    spec + 9) == 0)
				return d;
		return NULL;
	}
	if (strncmp(spec, "/dev/", 5) == 0)
		spec += 5;
	return blk_find(spec);
}

struct blkdev *blk_by_rdev(dev_t rdev)
{
	for (struct blkdev *d = devices; d; d = d->next)
		if (d->rdev == rdev)
			return d;
	return NULL;
}

int blk_rw(struct blkdev *d, uint64_t lba, unsigned count, void *buf,
    bool write)
{
	if (lba > d->nsectors || count > d->nsectors - lba)
		return -EIO;
	if (write && d->disk->readonly)
		return -EROFS;
	if (count == 0)
		return 0;
	return d->disk->rw(d->disk, d->start + lba, count, buf, write);
}

/* ------------------------------------------------------------ /dev nodes */

static struct blkdev *file_dev(struct file *f)
{
	return f->priv;
}

/*
 * Byte-addressed I/O on sectors: whole sectors go straight through, the
 * partial ones at either end through a bounce sector.
 */
static ssize_t blk_io(struct file *f, void *buf, size_t n, off_t *off,
    bool write)
{
	struct blkdev *d = file_dev(f);
	uint64_t size = d->nsectors * SECTOR_SIZE;
	uint64_t pos = *off;
	char *p = buf, *bounce = NULL;
	size_t done = 0;
	int err = 0;

	if (pos >= size)
		return write ? -ENOSPC : 0;
	if (n > size - pos)
		n = size - pos;
	while (done < n) {
		uint64_t lba = pos / SECTOR_SIZE;
		size_t skip = pos % SECTOR_SIZE;
		size_t left = n - done;

		if (skip == 0 && left >= SECTOR_SIZE) {
			/* Whole sectors, up to 64 KiB at a time. */
			unsigned count = MIN(left / SECTOR_SIZE, 128u);
			char *tmp = kmalloc(count * SECTOR_SIZE);
			if (!tmp) {
				err = -ENOMEM;
				break;
			}
			if (write && copy_from_user(tmp, p + done,
			    count * SECTOR_SIZE)) {
				kfree(tmp);
				err = -EFAULT;
				break;
			}
			err = blk_rw(d, lba, count, tmp, write);
			if (!err && !write && copy_to_user(p + done, tmp,
			    count * SECTOR_SIZE))
				err = -EFAULT;
			kfree(tmp);
			if (err)
				break;
			done += count * SECTOR_SIZE;
			pos += count * SECTOR_SIZE;
			continue;
		}
		if (!bounce && !(bounce = kmalloc(SECTOR_SIZE))) {
			err = -ENOMEM;
			break;
		}
		size_t chunk = MIN(SECTOR_SIZE - skip, left);
		if ((err = blk_rw(d, lba, 1, bounce, false)))
			break;
		if (write) {
			if (copy_from_user(bounce + skip, p + done, chunk)) {
				err = -EFAULT;
				break;
			}
			if ((err = blk_rw(d, lba, 1, bounce, true)))
				break;
		} else if (copy_to_user(p + done, bounce + skip, chunk)) {
			err = -EFAULT;
			break;
		}
		done += chunk;
		pos += chunk;
	}
	kfree(bounce);
	*off = pos;
	return done ? (ssize_t)done : err;
}

static ssize_t blk_read(struct file *f, void *buf, size_t n, off_t *off)
{
	return blk_io(f, buf, n, off, false);
}

static ssize_t blk_write(struct file *f, const void *buf, size_t n,
    off_t *off)
{
	return blk_io(f, (void *)buf, n, off, true);
}

/* Linux's block ioctls, with their numbers on i386. */
#define BLKRRPART	0x125f
#define BLKGETSIZE	0x1260
#define BLKFLSBUF	0x1261
#define BLKSSZGET	0x1268
#define BLKGETSIZE64	0x80041272

static int blk_ioctl(struct file *f, unsigned long req, void *arg)
{
	struct blkdev *d = file_dev(f);

	switch (req) {
	case BLKGETSIZE64: {
		uint64_t bytes = d->nsectors * SECTOR_SIZE;
		return copy_to_user(arg, &bytes, sizeof(bytes));
	}
	case BLKGETSIZE: {
		unsigned long sectors = d->nsectors;
		return copy_to_user(arg, &sectors, sizeof(sectors));
	}
	case BLKSSZGET: {
		int size = SECTOR_SIZE;
		return copy_to_user(arg, &size, sizeof(size));
	}
	case BLKFLSBUF:
		return 0;		/* writes are not buffered */
	case BLKRRPART:
		if (d->partno)
			return -EINVAL;
		if (current->cred.euid != 0)
			return -EACCES;
		return blk_rescan(d);
	default:
		return -ENOTTY;
	}
}

static int blk_open(struct inode *ino, struct file *f)
{
	/* devfs nodes point at their device; others are found by number. */
	struct blkdev *d = ino->dev == DEV_DEVFS ? ino->priv :
	    blk_by_rdev(ino->rdev);

	if (!d)
		return -ENXIO;		/* a partition since removed */
	d->users++;
	f->priv = d;
	return 0;
}

static void blk_release(struct file *f)
{
	file_dev(f)->users--;
}

const struct file_ops blk_fops = {
	.open = blk_open,
	.release = blk_release,
	.read = blk_read,
	.write = blk_write,
	.ioctl = blk_ioctl,
};

static void add_device(struct blkdev *d)
{
	struct blkdev **pp = &devices;

	d->rdev = MKDEV(BLK_MAJOR, next_minor++ & 0xff);
	while (*pp)
		pp = &(*pp)->next;
	d->next = NULL;
	*pp = d;
	devfs_add(d->name, S_IFBLK | 0660, d->rdev, &blk_fops, d);
}

/* ------------------------------------------------------------ partitions */

static struct blkdev *add_partition(struct blkdev *disk, int partno,
    uint64_t start, uint64_t count)
{
	struct blkdev *p;
	size_t len = strlen(disk->name);
	bool digit = len && disk->name[len - 1] >= '0' &&
	    disk->name[len - 1] <= '9';

	if (start >= disk->nsectors || count == 0)
		return NULL;
	if (count > disk->nsectors - start)
		count = disk->nsectors - start;
	if (!(p = kzalloc(sizeof(*p))))
		return NULL;
	snprintf(p->name, sizeof(p->name), digit ? "%sp%d" : "%s%d",
	    disk->name, partno);
	p->nsectors = count;
	p->disk = disk;
	p->start = start;
	p->partno = partno;
	add_device(p);
	printk("%s: %llu MiB at sector %llu\n", p->name,
	    (unsigned long long)(count / 2048), (unsigned long long)start);
	return p;
}

/* A GUID as GPT stores it (mixed endian) in its usual text form. */
static void format_guid(const uint8_t g[16], char *out)
{
	snprintf(out, 37, "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-"
	    "%02x%02x%02x%02x%02x%02x", g[3], g[2], g[1], g[0], g[5], g[4],
	    g[7], g[6], g[8], g[9], g[10], g[11], g[12], g[13], g[14], g[15]);
}

struct gpt_header {
	char		signature[8];	/* "EFI PART" */
	uint32_t	revision, header_size, header_crc, reserved;
	uint64_t	my_lba, alternate_lba, first_usable, last_usable;
	uint8_t		disk_guid[16];
	uint64_t	entries_lba;
	uint32_t	nentries, entry_size, entries_crc;
} __packed;

struct gpt_entry {
	uint8_t		type[16], guid[16];
	uint64_t	first, last, attributes;
	uint16_t	name[36];
} __packed;

static bool read_gpt(struct blkdev *disk, char *buf)
{
	struct gpt_header h;

	if (blk_rw(disk, 1, 1, buf, false))
		return false;
	memcpy(&h, buf, sizeof(h));
	if (memcmp(h.signature, "EFI PART", 8) != 0 || h.entry_size < 128 ||
	    h.nentries > 256)
		return false;
	for (uint32_t i = 0; i < h.nentries; i++) {
		uint64_t byte = (uint64_t)i * h.entry_size;
		if (blk_rw(disk, h.entries_lba + byte / SECTOR_SIZE, 1, buf,
		    false))
			break;
		struct gpt_entry *e = (void *)(buf + byte % SECTOR_SIZE);
		static const uint8_t unused[16];
		if (memcmp(e->type, unused, 16) != 0 && e->last >= e->first) {
			struct blkdev *p = add_partition(disk, i + 1, e->first,
			    e->last - e->first + 1);
			if (p)
				format_guid(e->guid, p->partuuid);
		}
	}
	return true;
}

struct mbr_entry {
	uint8_t		boot, chs_first[3], type, chs_last[3];
	uint32_t	lba, count;
} __packed;

static bool is_extended(uint8_t type)
{
	return type == 0x05 || type == 0x0f || type == 0x85;
}

static void read_mbr(struct blkdev *disk, char *buf)
{
	struct mbr_entry e[4];

	memcpy(e, buf + 446, sizeof(e));
	for (int i = 0; i < 4; i++) {
		if (!e[i].type || !e[i].count)
			continue;
		if (!is_extended(e[i].type)) {
			add_partition(disk, i + 1, e[i].lba, e[i].count);
			continue;
		}
		/* Logical partitions: a chain of EBRs, numbered from 5. */
		uint32_t ext = e[i].lba, ebr = ext;
		for (int n = 5; n < 64; n++) {
			struct mbr_entry l[2];
			if (blk_rw(disk, ebr, 1, buf, false) ||
			    (uint8_t)buf[510] != 0x55 || (uint8_t)buf[511] != 0xaa)
				break;
			memcpy(l, buf + 446, sizeof(l));
			if (l[0].type && l[0].count)
				add_partition(disk, n, ebr + l[0].lba,
				    l[0].count);
			if (!is_extended(l[1].type) || !l[1].lba)
				break;
			ebr = ext + l[1].lba;
		}
	}
}

static void scan(struct blkdev *disk)
{
	char *buf = kmalloc(SECTOR_SIZE);

	if (!buf)
		return;
	if (blk_rw(disk, 0, 1, buf, false) == 0 &&
	    (uint8_t)buf[510] == 0x55 && (uint8_t)buf[511] == 0xaa) {
		struct mbr_entry first;
		memcpy(&first, buf + 446, sizeof(first));
		/* A protective MBR (type 0xee) means a GPT follows. */
		if (first.type != 0xee || !read_gpt(disk, buf)) {
			blk_rw(disk, 0, 1, buf, false);
			read_mbr(disk, buf);
		}
	}
	kfree(buf);
}

void blk_name_sd(struct blkdev *disk)
{
	static unsigned n;

	if (n < 26)
		snprintf(disk->name, sizeof(disk->name), "sd%c", 'a' + n);
	else
		snprintf(disk->name, sizeof(disk->name), "sd%c%c",
		    'a' + n / 26 - 1, 'a' + n % 26);
	n++;
}

void blk_register(struct blkdev *disk)
{
	disk->disk = disk;
	disk->start = 0;
	disk->partno = 0;
	add_device(disk);
	printk("%s: %llu MiB%s%s\n", disk->name,
	    (unsigned long long)(disk->nsectors / 2048),
	    disk->model ? ", " : "", disk->model ? disk->model : "");
	scan(disk);
}

/*
 * Forget a disk's partitions and read its table again (BLKRRPART), unless
 * one is open or mounted.
 */
int blk_rescan(struct blkdev *disk)
{
	struct blkdev **pp = &devices, *d;

	for (d = devices; d; d = d->next)
		if (d->disk == disk && d != disk && d->users)
			return -EBUSY;
	while ((d = *pp)) {
		if (d->disk == disk && d != disk) {
			*pp = d->next;
			devfs_remove(d->name);
			kfree(d);
		} else {
			pp = &d->next;
		}
	}
	scan(disk);
	return 0;
}
