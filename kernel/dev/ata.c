/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * ATA disks on IDE controllers (PCI class 01:01), driven by programmed
 * I/O with polling.  A channel in compatibility mode uses the legacy
 * ports (0x1f0 and 0x170, as the PIIX and most other IDE controllers,
 * VirtualBox's and QEMU's included, decode them); one in native mode,
 * as on many SATA controllers set to IDE, has its ports in the PCI BARs.
 * 48-bit LBA when the drive has it, so disks over 128 GiB work.  ATAPI
 * (CD) drives are found and skipped.  A drive that stays busy is given a
 * software reset rather than left to time out on every command.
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

/*
 * Status is not valid until 400 ns after a command or a drive select;
 * four reads of the alternate status register take that long.
 */
static void settle(struct ata_drive *a)
{
	for (int i = 0; i < 4; i++)
		inb(a->ctrl);
}

/* -EIO if the drive reports an error, -ETIMEDOUT if it stays busy. */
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
	return -ETIMEDOUT;
}

/* Software reset of the channel (both drives), interrupts still off. */
static void reset(struct ata_drive *a)
{
	printk("%s: not responding, resetting the channel\n", a->blk.name);
	outb(a->ctrl, 0x06);
	udelay(5);
	outb(a->ctrl, 0x02);
	udelay(2000);
	wait_ready(a, false);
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
		settle(a);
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
			settle(a);
			err = wait_ready(a, false);
		}
		lba += n;
		count -= n;
	}
	if (err == -ETIMEDOUT) {
		reset(a);
		err = -EIO;
	}
	return err;
}

/* IDENTIFY: is there an ATA disk here, and how big is it? */
static bool identify(struct ata_drive *a)
{
	uint16_t id[256];

	outb(a->base + REG_DRIVE, 0xa0 | (a->slave << 4));
	settle(a);
	outb(a->base + REG_COUNT, 0);
	outb(a->base + REG_LBA0, 0);
	outb(a->base + REG_LBA1, 0);
	outb(a->base + REG_LBA2, 0);
	outb(a->base + REG_COMMAND, CMD_IDENTIFY);
	settle(a);
	uint8_t st = inb(a->base + REG_STATUS);
	if (st == 0 || st == 0xff)
		return false;		/* nothing on this channel position */
	for (unsigned i = 0; i < 100000 && (inb(a->base + REG_STATUS) &
	    ST_BSY); i++)
		udelay(10);
	/* ATAPI and SATA-in-legacy-mode signatures: not a plain disk. */
	uint8_t sig1 = inb(a->base + REG_LBA1), sig2 = inb(a->base + REG_LBA2);
	if (sig1 == 0x14 && sig2 == 0xeb)
		printk("ata: ATAPI device at %x %s, skipped\n", a->base,
		    a->slave ? "slave" : "master");
	if (sig1 || sig2)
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

static void probe_channel(uint16_t base, uint16_t ctrl)
{
	if (inb(base + REG_STATUS) == 0xff)
		return;		/* floating bus: no channel */
	/* No interrupts: this driver polls. */
	outb(ctrl, 0x02);
	for (int sl = 0; sl < 2; sl++) {
		struct ata_drive *a = kzalloc(sizeof(*a));
		if (!a)
			return;
		a->base = base;
		a->ctrl = ctrl;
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

void ata_init(void)
{
	static const uint16_t legacy[2][2] = { { 0x1f0, 0x3f6 }, { 0x170, 0x376 } };
	bool claimed[2] = { false, false };
	struct pci_dev ide;

	/* Legacy ports only answer if an IDE controller is there. */
	for (int n = 0; pci_find_class(PCI_CLASS_STORAGE, 0x01, 0xff, n, &ide);
	    n++) {
		pci_enable(&ide);
		pci_intx_off(&ide);
		for (int ch = 0; ch < 2; ch++) {
			/* Programming interface bits 0 and 2: native mode. */
			if (ide.progif & (1 << (2 * ch))) {
				uint16_t base = pci_iobar(&ide, 2 * ch);
				uint16_t ctrl = pci_iobar(&ide, 2 * ch + 1);
				if (base && ctrl)
					probe_channel(base, ctrl + 2);
			} else if (!claimed[ch]) {
				claimed[ch] = true;
				probe_channel(legacy[ch][0], legacy[ch][1]);
			}
		}
	}
}
