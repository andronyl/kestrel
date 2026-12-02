/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _BLK_H
#define _BLK_H

#include <kernel.h>

#define SECTOR_SIZE	512

/*
 * A block device: a disk, or a partition of one.  Drivers fill in name,
 * nsectors and rw, and register the disk; the block layer finds its
 * partitions and makes /dev nodes for all of them.
 */
struct blkdev {
	char		name[16];
	uint64_t	nsectors;	/* of SECTOR_SIZE bytes */
	/* Transfer count sectors at lba; buf is any kernel memory. */
	int		(*rw)(struct blkdev *d, uint64_t lba, unsigned count,
			    void *buf, bool write);
	void		*priv;
	bool		readonly;
	const char	*model;		/* for /proc/partitions readers */

	/* Set by the block layer */
	struct blkdev	*disk;		/* the whole disk (itself for one) */
	uint64_t	start;		/* first sector on the disk */
	int		partno;		/* 0 for a whole disk */
	char		partuuid[37];	/* GPT partition GUID, if any */
	dev_t		rdev;
	unsigned	users;		/* opens and mounts */
	struct blkdev	*next;
};

void blk_register(struct blkdev *disk);
/* Name a disk sda, sdb, ... (ATA and SATA disks share the letters). */
void blk_name_sd(struct blkdev *disk);
int blk_rescan(struct blkdev *disk);
int blk_rw(struct blkdev *d, uint64_t lba, unsigned count, void *buf,
    bool write);
struct blkdev *blk_find(const char *name);
/* A device by name: "sda1", "/dev/sda1" or "PARTUUID=..." (any case). */
struct blkdev *blk_lookup(const char *spec);
struct blkdev *blk_by_rdev(dev_t rdev);
struct blkdev *blk_list(void);
void blk_init(void);

/* Disk drivers: each finds its devices and registers them. */
void ata_init(void);
void ahci_init(void);
void nvme_init(void);
void virtio_blk_init(void);

/* Busy-wait, for drivers polling hardware before the scheduler runs. */
void udelay(unsigned us);

#endif
