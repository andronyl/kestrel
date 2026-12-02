/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * SATA disks on AHCI controllers (PCI class 01:06:01): the SATA ports of
 * Intel and AMD chipsets, and the ICH controllers VirtualBox and QEMU
 * emulate.
 *
 * The block layer is synchronous, so each port runs one command at a
 * time, in slot 0.  A port has one page for its command list, the FISes
 * the device sends back and the single command table, and a second page
 * for IDENTIFY data and as a bounce buffer.  Data moves by DMA straight
 * to and from the caller's buffer: the kernel maps memory linearly, so a
 * buffer is physically contiguous and a few large PRD entries cover it.
 * Completion is polled, with the HBA's interrupts off; every wait has a
 * time limit, and a port whose device stops answering is reset.
 */
#include <blk.h>
#include <mm.h>
#include <pci.h>
#include <x86.h>

#include <abi/errno.h>

/* HBA registers */
#define HBA_CAP		0x00
#define HBA_GHC		0x04
#define HBA_PI		0x0c
#define HBA_VS		0x10
#define HBA_CAP2	0x24
#define HBA_BOHC	0x28

#define CAP_SSS		(1u << 27)	/* staggered spin-up */
#define GHC_IE		(1u << 1)
#define GHC_AE		(1u << 31)
#define CAP2_BOH	(1u << 0)	/* BIOS/OS handoff */
#define BOHC_BOS	(1u << 0)
#define BOHC_OOS	(1u << 1)
#define BOHC_BB		(1u << 4)

/* Port registers, at 0x100 + 0x80 * port */
#define PX_CLB		0x00
#define PX_CLBU		0x04
#define PX_FB		0x08
#define PX_FBU		0x0c
#define PX_IS		0x10
#define PX_IE		0x14
#define PX_CMD		0x18
#define PX_TFD		0x20
#define PX_SIG		0x24
#define PX_SSTS		0x28
#define PX_SCTL		0x2c
#define PX_SERR		0x30
#define PX_CI		0x38

#define CMD_ST		(1u << 0)
#define CMD_SUD		(1u << 1)
#define CMD_POD		(1u << 2)
#define CMD_FRE		(1u << 4)
#define CMD_FR		(1u << 14)
#define CMD_CR		(1u << 15)

/* Task file, host bus, interface and data errors */
#define IS_ERRORS	(1u << 30 | 1u << 29 | 1u << 28 | 1u << 27)

#define TFD_ERR		0x01
#define TFD_DRQ		0x08
#define TFD_BSY		0x80

#define SSTS_DET	0x0f
#define DET_PRESENT	1		/* device seen, link not up */
#define DET_UP		3

#define SIG_ATA		0x00000101
#define SIG_ATAPI	0xeb140101

#define ATA_READ_DMA		0xc8
#define ATA_READ_DMA_EXT	0x25
#define ATA_WRITE_DMA		0xca
#define ATA_WRITE_DMA_EXT	0x35
#define ATA_FLUSH		0xe7
#define ATA_FLUSH_EXT		0xea
#define ATA_IDENTIFY		0xec

#define FIS_H2D		0x27

struct cmd_header {
	uint16_t	flags;		/* FIS length in dwords, W bit */
	uint16_t	prdtl;		/* PRD entries */
	uint32_t	prdbc;		/* bytes transferred */
	uint32_t	ctba, ctbau;
	uint32_t	reserved[4];
};

#define HDR_WRITE	(1u << 6)

struct prd {
	uint32_t	dba, dbau, reserved;
	uint32_t	dbc;		/* byte count - 1 */
};

#define PRD_MAX		(4u << 20)	/* bytes one entry can describe */
#define MAX_PRDS	8

struct cmd_table {
	uint8_t		cfis[64];
	uint8_t		acmd[16];
	uint8_t		reserved[48];
	struct prd	prdt[MAX_PRDS];
};

/* Where things go in a port's first page; the alignments are the HBA's. */
#define CL_OFFSET	0		/* 1 KiB aligned */
#define FIS_OFFSET	1024		/* 256 bytes aligned */
#define CT_OFFSET	1280		/* 128 bytes aligned */

/* Sectors per command: LBA48 allows 65536, the PRD table limits us. */
#define MAX_SECTORS	(MAX_PRDS * PRD_MAX / SECTOR_SIZE)
#define BOUNCE_SECTORS	(PAGE_SIZE / SECTOR_SIZE)

/* Time limits, in milliseconds */
#define T_STOP		500		/* a port's DMA engines to stop */
#define T_LINK		50		/* a link to come up by itself */
#define T_COMRESET	1000		/* ... and after a reset */
#define T_READY		10000		/* a device to finish its reset */
#define T_COMMAND	30000		/* any command, a cache flush included */

struct ahci_port {
	struct blkdev	blk;
	volatile uint32_t *regs;
	struct cmd_header *cl;
	struct cmd_table *ct;
	void		*bounce;	/* one page */
	bool		lba48;
	int		hba, port;
	char		model[41];
};

static uint32_t rd(volatile uint32_t *regs, unsigned reg)
{
	return regs[reg / 4];
}

static void wr(volatile uint32_t *regs, unsigned reg, uint32_t val)
{
	regs[reg / 4] = val;
}

/* Wait until (reg & mask) == want; false if ms milliseconds pass first. */
static bool wait_reg(volatile uint32_t *regs, unsigned reg, uint32_t mask,
    uint32_t want, unsigned ms)
{
	for (unsigned i = 0; i < ms * 100; i++) {
		if ((rd(regs, reg) & mask) == want)
			return true;
		udelay(10);
	}
	return (rd(regs, reg) & mask) == want;
}

static void warn(struct ahci_port *p, const char *what)
{
	printk("ahci%d port %d: %s (status %02x, error %02x)\n", p->hba,
	    p->port, what, rd(p->regs, PX_TFD) & 0xff,
	    (rd(p->regs, PX_TFD) >> 8) & 0xff);
}

/* Stop the command engine, then FIS reception, as the HBA requires. */
static bool port_stop(struct ahci_port *p)
{
	wr(p->regs, PX_CMD, rd(p->regs, PX_CMD) & ~CMD_ST);
	if (!wait_reg(p->regs, PX_CMD, CMD_CR, 0, T_STOP))
		return false;
	wr(p->regs, PX_CMD, rd(p->regs, PX_CMD) & ~CMD_FRE);
	return wait_reg(p->regs, PX_CMD, CMD_FR, 0, T_STOP);
}

/*
 * COMRESET: hold the link in reset for a millisecond and let it come back
 * up.  Partial and slumber power states stay disabled: nothing here would
 * wake the link from them.
 */
static bool port_comreset(struct ahci_port *p)
{
	uint32_t sctl = rd(p->regs, PX_SCTL) & ~0xf0fu;

	wr(p->regs, PX_SCTL, sctl | 0x301);
	udelay(1000);
	wr(p->regs, PX_SCTL, sctl | 0x300);
	if (!wait_reg(p->regs, PX_SSTS, SSTS_DET, DET_UP, T_COMRESET))
		return false;
	/* The device's first FIS does not reach PxTFD while errors stand. */
	wr(p->regs, PX_SERR, ~0u);
	return true;
}

/* Wait for the device to clear BSY and DRQ after a reset. */
static bool device_ready(struct ahci_port *p)
{
	return wait_reg(p->regs, PX_TFD, TFD_BSY | TFD_DRQ, 0, T_READY);
}

static bool port_start(struct ahci_port *p)
{
	if (!wait_reg(p->regs, PX_CMD, CMD_CR, 0, T_STOP))
		return false;
	wr(p->regs, PX_CMD, rd(p->regs, PX_CMD) | CMD_FRE);
	wr(p->regs, PX_CMD, rd(p->regs, PX_CMD) | CMD_ST);
	return true;
}

/*
 * After a failed command: stop the port, clear its errors and, if the
 * device is still busy, reset the link, so the next command has a chance.
 */
static void port_recover(struct ahci_port *p)
{
	wr(p->regs, PX_CMD, rd(p->regs, PX_CMD) & ~CMD_ST);
	wait_reg(p->regs, PX_CMD, CMD_CR, 0, T_STOP);
	wr(p->regs, PX_SERR, ~0u);
	wr(p->regs, PX_IS, ~0u);
	if (rd(p->regs, PX_TFD) & (TFD_BSY | TFD_DRQ)) {
		if (!port_comreset(p) || !device_ready(p))
			warn(p, "device does not recover from a reset");
	}
	port_start(p);
}

/* Run one command; buf (len bytes) is read or written by DMA. */
static int exec(struct ahci_port *p, uint8_t cmd, bool ext, uint64_t lba,
    unsigned count, void *buf, size_t len, bool write)
{
	struct cmd_table *t = p->ct;
	uint8_t *fis = t->cfis;
	uintptr_t pa = buf ? V2P(buf) : 0;
	unsigned n = 0;

	memset(t, 0, sizeof(*t));
	fis[0] = FIS_H2D;
	fis[1] = 0x80;			/* a command, not device control */
	fis[2] = cmd;
	fis[4] = lba;
	fis[5] = lba >> 8;
	fis[6] = lba >> 16;
	fis[7] = 0x40 | (ext ? 0 : (lba >> 24) & 0x0f);	/* LBA mode */
	fis[8] = lba >> 24;
	fis[9] = lba >> 32;
	fis[10] = lba >> 40;
	fis[12] = count;
	fis[13] = count >> 8;
	for (; len; n++) {
		uint32_t chunk = MIN(len, PRD_MAX);
		t->prdt[n].dba = pa;
		t->prdt[n].dbc = chunk - 1;
		pa += chunk;
		len -= chunk;
	}
	p->cl[0] = (struct cmd_header){
		.flags = 5 | (write ? HDR_WRITE : 0),
		.prdtl = n,
		.ctba = V2P(t),
	};
	barrier();

	if (!wait_reg(p->regs, PX_TFD, TFD_BSY | TFD_DRQ, 0, T_COMMAND)) {
		warn(p, "device stays busy");
		port_recover(p);
		return -EIO;
	}
	wr(p->regs, PX_IS, ~0u);
	wr(p->regs, PX_CI, 1);
	for (unsigned i = 0; i < T_COMMAND * 100; i++) {
		if (!(rd(p->regs, PX_CI) & 1))
			break;
		if (rd(p->regs, PX_IS) & IS_ERRORS)
			break;
		udelay(10);
	}
	barrier();
	if ((rd(p->regs, PX_CI) & 1) || (rd(p->regs, PX_IS) & IS_ERRORS) ||
	    (rd(p->regs, PX_TFD) & TFD_ERR)) {
		warn(p, rd(p->regs, PX_CI) & 1 ? "command timed out" :
		    "command failed");
		port_recover(p);
		return -EIO;
	}
	return 0;
}

static int ahci_rw(struct blkdev *d, uint64_t lba, unsigned count, void *buf,
    bool write)
{
	struct ahci_port *p = d->priv;
	/* PRD entries need even addresses; anything else goes via bounce. */
	bool bounce = (uintptr_t)buf & 1;
	unsigned max = bounce ? BOUNCE_SECTORS : p->lba48 ? MAX_SECTORS : 256;
	uint8_t cmd = write ?
	    (p->lba48 ? ATA_WRITE_DMA_EXT : ATA_WRITE_DMA) :
	    (p->lba48 ? ATA_READ_DMA_EXT : ATA_READ_DMA);
	char *b = buf;
	int err = 0;

	while (count && !err) {
		unsigned n = MIN(count, max);
		size_t len = n * SECTOR_SIZE;
		if (bounce && write)
			memcpy(p->bounce, b, len);
		err = exec(p, cmd, p->lba48, lba, n, bounce ? p->bounce : b,
		    len, write);
		if (!err && bounce && !write)
			memcpy(b, p->bounce, len);
		lba += n;
		count -= n;
		b += len;
	}
	/* Nothing above the driver flushes, so a write is done when stored. */
	if (write && !err)
		err = exec(p, p->lba48 ? ATA_FLUSH_EXT : ATA_FLUSH, p->lba48,
		    0, 0, NULL, 0, false);
	return err;
}

static bool identify(struct ahci_port *p)
{
	uint16_t *id = p->bounce;

	if (exec(p, ATA_IDENTIFY, false, 0, 0, id, SECTOR_SIZE, false))
		return false;
	/* Words 117-118 give the logical sector size in words, if not 256. */
	if ((id[106] & 0xd000) == 0x5000 &&
	    (id[117] | (uint32_t)id[118] << 16) != SECTOR_SIZE / 2) {
		warn(p, "sectors are not 512 bytes, skipped");
		return false;
	}
	p->lba48 = id[83] & (1 << 10);
	p->blk.nsectors = p->lba48 ?
	    ((uint64_t)id[103] << 48 | (uint64_t)id[102] << 32 |
	    (uint64_t)id[101] << 16 | id[100]) :
	    ((uint32_t)id[61] << 16 | id[60]);
	/* The model string is in byte-swapped words, padded with spaces. */
	for (int i = 0; i < 20; i++) {
		p->model[2 * i] = id[27 + i] >> 8;
		p->model[2 * i + 1] = id[27 + i] & 0xff;
	}
	for (int i = 39; i >= 0 && p->model[i] == ' '; i--)
		p->model[i] = '\0';
	return p->blk.nsectors != 0;
}

/* Bring up one port; true if it has a disk, now registered. */
static bool port_init(struct ahci_port *p, uint32_t cap)
{
	uintptr_t pa;
	char *page;

	if (!port_stop(p)) {
		warn(p, "port does not stop, skipped");
		return false;
	}
	if (!(pa = pmm_alloc_contig(2)))
		return false;
	page = P2V(pa);
	memset(page, 0, 2 * PAGE_SIZE);
	p->cl = (void *)(page + CL_OFFSET);
	p->ct = (void *)(page + CT_OFFSET);
	p->bounce = page + PAGE_SIZE;
	wr(p->regs, PX_CLB, pa + CL_OFFSET);
	wr(p->regs, PX_CLBU, 0);
	wr(p->regs, PX_FB, pa + FIS_OFFSET);
	wr(p->regs, PX_FBU, 0);
	wr(p->regs, PX_SERR, ~0u);
	wr(p->regs, PX_IS, ~0u);
	wr(p->regs, PX_IE, 0);

	/* Spin the device up (if the HBA staggers that) and power it. */
	uint32_t cmd = rd(p->regs, PX_CMD) | CMD_FRE | CMD_POD;
	if (cap & CAP_SSS)
		cmd |= CMD_SUD;
	wr(p->regs, PX_CMD, cmd);

	/*
	 * Firmware normally leaves the link up.  If it is down but a device
	 * is there, or the port was taken offline, reset it; with nothing
	 * attached, the port stays empty.
	 */
	if (!wait_reg(p->regs, PX_SSTS, SSTS_DET, DET_UP, T_LINK)) {
		if ((rd(p->regs, PX_SSTS) & SSTS_DET) == 0 ||
		    !port_comreset(p))
			goto fail;
	}
	wr(p->regs, PX_SERR, ~0u);
	if (!device_ready(p) && (!port_comreset(p) || !device_ready(p))) {
		warn(p, "device does not become ready, skipped");
		goto fail;
	}

	uint32_t sig = rd(p->regs, PX_SIG);
	if (sig == SIG_ATAPI) {
		printk("ahci%d port %d: ATAPI device, skipped\n", p->hba,
		    p->port);
		goto fail;
	}
	if (sig != SIG_ATA) {
		printk("ahci%d port %d: device with signature %08x, skipped\n",
		    p->hba, p->port, sig);
		goto fail;
	}
	if (!port_start(p) || !identify(p)) {
		warn(p, "IDENTIFY failed, skipped");
		goto fail;
	}
	return true;

fail:
	port_stop(p);
	wr(p->regs, PX_CLB, 0);
	wr(p->regs, PX_FB, 0);
	pmm_free(pa);
	pmm_free(pa + PAGE_SIZE);
	return false;
}

/*
 * Take the HBA from the firmware, if it offers a handoff: ask, then give
 * it 25 ms to let go, or two seconds if it says it is busy.
 */
static void bios_handoff(volatile uint32_t *hba)
{
	if (!(rd(hba, HBA_CAP2) & CAP2_BOH))
		return;
	wr(hba, HBA_BOHC, rd(hba, HBA_BOHC) | BOHC_OOS);
	if (!wait_reg(hba, HBA_BOHC, BOHC_BOS, 0, 25) &&
	    (rd(hba, HBA_BOHC) & BOHC_BB))
		wait_reg(hba, HBA_BOHC, BOHC_BOS, 0, 2000);
}

static void hba_init(const struct pci_dev *dev, int n)
{
	uintptr_t abar = pci_bar(dev, 5);
	size_t size = pci_bar_size(dev, 5);
	volatile uint32_t *hba;

	if (!abar || size < 0x100) {
		printk("ahci%d: no usable register BAR\n", n);
		return;
	}
	pci_enable(dev);
	pci_intx_off(dev);
	if (!(hba = ioremap(abar, size)))
		return;
	bios_handoff(hba);
	wr(hba, HBA_GHC, rd(hba, HBA_GHC) | GHC_AE);
	wr(hba, HBA_GHC, rd(hba, HBA_GHC) & ~GHC_IE);

	uint32_t cap = rd(hba, HBA_CAP), pi = rd(hba, HBA_PI);
	uint32_t vs = rd(hba, HBA_VS);
	printk("ahci%d: AHCI %x.%x, %u ports, at %08x\n", n, vs >> 16,
	    (vs >> 8) & 0xff, (cap & 0x1f) + 1, (unsigned)abar);
	for (int i = 0; i < 32; i++) {
		if (!(pi & (1u << i)) || 0x100 + 0x80u * (i + 1) > size)
			continue;
		struct ahci_port *p = kzalloc(sizeof(*p));
		if (!p)
			return;
		p->regs = hba + (0x100 + 0x80 * i) / 4;
		p->hba = n;
		p->port = i;
		if (!port_init(p, cap)) {
			kfree(p);
			continue;
		}
		blk_name_sd(&p->blk);
		p->blk.rw = ahci_rw;
		p->blk.priv = p;
		p->blk.model = p->model;
		blk_register(&p->blk);
	}
}

void ahci_init(void)
{
	struct pci_dev dev;

	for (int n = 0; pci_find_class(PCI_CLASS_STORAGE, 0x06, 0x01, n, &dev);
	    n++)
		hba_init(&dev, n);
}
