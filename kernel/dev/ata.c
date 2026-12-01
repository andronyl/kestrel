/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * ATA disks on the legacy IDE ports (0x1f0 and 0x170, as the PIIX and
 * most other IDE controllers, VirtualBox's and QEMU's included, decode
 * them), driven by programmed I/O with polling.  48-bit LBA when the
 * drive has it, so disks over 128 GiB work.  ATAPI (CD) drives are
 * found and skipped.
 */
#include <blk.h>
#include <mm.h>
#include <pci.h>
#include <x86.h>

#include <abi/errno.h>

/* Registers, as offsets from the command block base */
#define REG_DATA	0
#define REG_ERROR	1
#define REG_COUNT	2
#define REG_LBA0	3
#define REG_LBA1	4
#define REG_LBA2	5
#define REG_DRIVE	6
#define REG_STATUS	7
#define REG_COMMAND	7

#define ST_ERR		0x01
#define ST_DRQ		0x08
#define ST_DF		0x20
#define ST_DRDY		0x40
#define ST_BSY		0x80

#define CMD_READ_PIO		0x20
#define CMD_READ_PIO_EXT	0x24
#define CMD_WRITE_PIO		0x30
#define CMD_WRITE_PIO_EXT	0x34
#define CMD_FLUSH		0xe7
#define CMD_FLUSH_EXT		0xea
#define CMD_IDENTIFY		0xec

struct ata_drive {
	struct blkdev	blk;
	uint16_t	base, ctrl;
	bool		slave, lba48;
	char		model[41];
};

static int wait_ready(struct ata_drive *a, bool drq)
{
	/* 30 s at most: a drive spinning up can take a while. */
	for (unsigned i = 0; i < 3000000; i++) {
		uint8_t st = inb(a->base + REG_STATUS);
		if (st & ST_BSY) {
			udelay(10);
			continue;
		}
		if (st & (ST_ERR | ST_DF))
			return -EIO;
		if (!drq || (st & ST_DRQ))
			return 0;
		udelay(10);
	}
	return -EIO;
}

static void select_lba(struct ata_drive *a, uint64_t lba, unsigned count)
{
	if (a->lba48) {
		outb(a->base + REG_DRIVE, 0x40 | (a->slave << 4));
		outb(a->base + REG_COUNT, count >> 8);
		outb(a->base + REG_LBA0, lba >> 24);
		outb(a->base + REG_LBA1, lba >> 32);
		outb(a->base + REG_LBA2, lba >> 40);
	} else {
		outb(a->base + REG_DRIVE, 0xe0 | (a->slave << 4) |
		    ((lba >> 24) & 0x0f));
	}
	outb(a->base + REG_COUNT, count & 0xff);
	outb(a->base + REG_LBA0, lba);
	outb(a->base + REG_LBA1, lba >> 8);
	outb(a->base + REG_LBA2, lba >> 16);
}

static int ata_rw(struct blkdev *d, uint64_t lba, unsigned count, void *buf,
    bool write)
{
	struct ata_drive *a = d->priv;
	uint16_t *p = buf;
	unsigned max = a->lba48 ? 65536 : 256;
	int err = 0;

	while (count && !err) {
		unsigned n = MIN(count, max);
		if ((err = wait_ready(a, false)))
			break;
		select_lba(a, lba, n);
		outb(a->base + REG_COMMAND, write ?
		    (a->lba48 ? CMD_WRITE_PIO_EXT : CMD_WRITE_PIO) :
		    (a->lba48 ? CMD_READ_PIO_EXT : CMD_READ_PIO));
		for (unsigned s = 0; s < n; s++) {
			if ((err = wait_ready(a, true)))
				break;
			if (write)
				outsw(a->base + REG_DATA, p, 256);
			else
				insw(a->base + REG_DATA, p, 256);
			p += 256;
		}
		if (write && !err) {
			outb(a->base + REG_COMMAND, a->lba48 ? CMD_FLUSH_EXT :
			    CMD_FLUSH);
			err = wait_ready(a, false);
		}
		lba += n;
		count -= n;
	}
	return err;
}

/* IDENTIFY: is there an ATA disk here, and how big is it? */
static bool identify(struct ata_drive *a)
{
	uint16_t id[256];

	outb(a->base + REG_DRIVE, 0xa0 | (a->slave << 4));
	udelay(400);
	outb(a->base + REG_COUNT, 0);
	outb(a->base + REG_LBA0, 0);
	outb(a->base + REG_LBA1, 0);
	outb(a->base + REG_LBA2, 0);
	outb(a->base + REG_COMMAND, CMD_IDENTIFY);
	uint8_t st = inb(a->base + REG_STATUS);
	if (st == 0 || st == 0xff)
		return false;		/* nothing on this channel position */
	for (unsigned i = 0; i < 100000 && (inb(a->base + REG_STATUS) &
	    ST_BSY); i++)
		udelay(10);
	/* ATAPI and SATA-in-legacy-mode signatures: not a plain disk. */
	if (inb(a->base + REG_LBA1) || inb(a->base + REG_LBA2))
		return false;
	if (wait_ready(a, true))
		return false;
	insw(a->base + REG_DATA, id, 256);

	a->lba48 = id[83] & (1 << 10);
	uint64_t sectors = a->lba48 ?
	    ((uint64_t)id[103] << 48 | (uint64_t)id[102] << 32 |
	    (uint64_t)id[101] << 16 | id[100]) :
	    ((uint32_t)id[61] << 16 | id[60]);
	if (!sectors)
		return false;
	a->blk.nsectors = sectors;
	/* The model string is in byte-swapped words, padded with spaces. */
	for (int i = 0; i < 20; i++) {
		a->model[2 * i] = id[27 + i] >> 8;
		a->model[2 * i + 1] = id[27 + i] & 0xff;
	}
	for (int i = 39; i >= 0 && a->model[i] == ' '; i--)
		a->model[i] = '\0';
	return true;
}

void ata_init(void)
{
	static const uint16_t bases[2][2] = { { 0x1f0, 0x3f6 }, { 0x170, 0x376 } };
	struct pci_dev ide;

	/* Legacy ports only answer if an IDE controller is there. */
	if (!pci_find_class(PCI_CLASS_STORAGE, 0x01, 0xff, 0, &ide))
		return;
	pci_enable(&ide);
	for (int ch = 0; ch < 2; ch++) {
		if (inb(bases[ch][0] + REG_STATUS) == 0xff)
			continue;	/* floating bus: no channel */
		/* No interrupts: this driver polls. */
		outb(bases[ch][1], 0x02);
		for (int sl = 0; sl < 2; sl++) {
			struct ata_drive *a = kzalloc(sizeof(*a));
			if (!a)
				return;
			a->base = bases[ch][0];
			a->ctrl = bases[ch][1];
			a->slave = sl;
			if (!identify(a)) {
				kfree(a);
				continue;
			}
			blk_name_sd(&a->blk);
			a->blk.rw = ata_rw;
			a->blk.priv = a;
			a->blk.model = a->model;
			blk_register(&a->blk);
		}
	}
}
