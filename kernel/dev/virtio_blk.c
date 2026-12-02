/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * Virtio block devices (PCI vendor 1af4): the paravirtual disks of QEMU
 * and other hypervisors, named vda, vdb, ...
 *
 * Two transports reach the same device.  The transitional device (1001,
 * QEMU's default) is driven through the legacy interface, a block of I/O
 * ports.  The modern-only device (1042) is driven through the structures
 * its vendor-specific PCI capabilities point at in memory BARs, and needs
 * the VERSION_1 feature.  Either way the driver negotiates features,
 * sets up queue 0 as a split virtqueue, and from then on the two differ
 * only in how the device is notified.
 *
 * A request is a chain of three descriptors: a header saying what to do
 * and where, the data (the caller's buffer, physically contiguous since
 * the kernel maps memory linearly), and a status byte for the device to
 * fill in.  The block layer is synchronous, so one request is in flight
 * at a time and always uses descriptors 0-2; the driver polls the used
 * ring with the device's interrupts suppressed.
 */
#include <blk.h>
#include <mm.h>
#include <pci.h>
#include <x86.h>

#include <abi/errno.h>

#define VIRTIO_VENDOR	0x1af4
#define DEV_LEGACY	0x1001
#define DEV_MODERN	0x1042

/* Device status */
#define S_ACKNOWLEDGE	1
#define S_DRIVER	2
#define S_DRIVER_OK	4
#define S_FEATURES_OK	8
#define S_FAILED	0x80

/* Feature bits */
#define F_SIZE_MAX	(1u << 1)
#define F_RO		(1u << 5)
#define F_FLUSH		(1u << 9)
#define F_VERSION_1	(1u << 0)	/* bit 32: in the high word */

/* Legacy I/O registers; the device configuration follows at 0x14. */
#define L_DEVICE_FEATURES	0x00
#define L_DRIVER_FEATURES	0x04
#define L_QUEUE_PFN		0x08
#define L_QUEUE_SIZE		0x0c
#define L_QUEUE_SELECT		0x0e
#define L_QUEUE_NOTIFY		0x10
#define L_STATUS		0x12
#define L_CONFIG		0x14

/* Modern common configuration structure */
#define C_DFSELECT	0x00
#define C_DF		0x04
#define C_GFSELECT	0x08
#define C_GF		0x0c
#define C_STATUS	0x14
#define C_GENERATION	0x15
#define C_Q_SELECT	0x16
#define C_Q_SIZE	0x18
#define C_Q_ENABLE	0x1c
#define C_Q_NOTIFY_OFF	0x1e
#define C_Q_DESC	0x20
#define C_Q_DRIVER	0x28
#define C_Q_DEVICE	0x30

/* Capability types */
#define CAP_COMMON	1
#define CAP_NOTIFY	2
#define CAP_DEVICE	4

/* Device configuration: capacity in sectors, then the largest segment. */
#define CFG_CAPACITY	0
#define CFG_SIZE_MAX	8

#define REQ_IN		0
#define REQ_OUT		1
#define REQ_FLUSH	4

#define DESC_NEXT	1
#define DESC_WRITE	2		/* the device writes this buffer */
#define AVAIL_NO_INTERRUPT 1

#define MAX_QUEUE	256
#define MAX_SECTORS	2048		/* 1 MiB */
#define T_REQUEST	30000		/* ms */

struct vring_desc {
	uint64_t	addr;
	uint32_t	len;
	uint16_t	flags, next;
};

struct vring_avail {
	uint16_t	flags, idx;
	uint16_t	ring[];
};

struct vring_used {
	uint16_t	flags, idx;
	struct {
		uint32_t id, len;
	} ring[];
};

struct req {
	uint32_t	type, reserved;
	uint64_t	sector;
	uint8_t		status;
};

struct vblk {
	struct blkdev	blk;
	bool		modern;
	uint16_t	io;			/* legacy: I/O port base */
	volatile uint8_t *common, *device;	/* modern: structures */
	volatile uint16_t *notify;
	struct vring_desc *desc;
	struct vring_avail *avail;
	volatile struct vring_used *used;
	uint16_t	qsize, used_idx;
	struct req	*req;			/* in a DMA page of its own */
	unsigned	max_sectors;
	bool		flush;
	bool		dead;
};

static uint8_t get_status(struct vblk *v)
{
	return v->modern ? v->common[C_STATUS] : inb(v->io + L_STATUS);
}

static void set_status(struct vblk *v, uint8_t s)
{
	if (v->modern)
		v->common[C_STATUS] = s;
	else
		outb(v->io + L_STATUS, s);
}

static uint32_t common32(struct vblk *v, unsigned off)
{
	return *(volatile uint32_t *)(v->common + off);
}

static void set_common16(struct vblk *v, unsigned off, uint16_t val)
{
	*(volatile uint16_t *)(v->common + off) = val;
}

static void set_common32(struct vblk *v, unsigned off, uint32_t val)
{
	*(volatile uint32_t *)(v->common + off) = val;
}

static void set_common64(struct vblk *v, unsigned off, uint64_t val)
{
	set_common32(v, off, val);
	set_common32(v, off + 4, val >> 32);
}

static uint32_t config32(struct vblk *v, unsigned off)
{
	return v->modern ? *(volatile uint32_t *)(v->device + off) :
	    inl(v->io + L_CONFIG + off);
}

/* The 64-bit capacity, read again if the device changed it meanwhile. */
static uint64_t capacity(struct vblk *v)
{
	uint8_t gen;
	uint64_t cap;

	do {
		gen = v->modern ? v->common[C_GENERATION] : 0;
		cap = config32(v, CFG_CAPACITY) |
		    (uint64_t)config32(v, CFG_CAPACITY + 4) << 32;
	} while (v->modern && gen != v->common[C_GENERATION]);
	return cap;
}

/*
 * Ring memory in the legacy layout, which suits both transports: the
 * descriptors, then the available ring, then on the next page the used
 * ring.  Returns the physical address.
 */
static uintptr_t alloc_ring(struct vblk *v, uint16_t size)
{
	size_t first = ALIGN_UP(16u * size + 6 + 2u * size, PAGE_SIZE);
	size_t len = first + ALIGN_UP(6 + 8u * size, PAGE_SIZE);
	uintptr_t pa = pmm_alloc_contig(len / PAGE_SIZE);

	if (!pa)
		return 0;
	memset(P2V(pa), 0, len);
	v->qsize = size;
	v->desc = P2V(pa);
	v->avail = P2V(pa + 16u * size);
	v->used = P2V(pa + first);
	v->avail->flags = AVAIL_NO_INTERRUPT;
	return pa;
}

static bool legacy_setup(struct vblk *v, uint32_t want)
{
	uint32_t features = inl(v->io + L_DEVICE_FEATURES) & want;
	uintptr_t ring;

	outl(v->io + L_DRIVER_FEATURES, features);
	outw(v->io + L_QUEUE_SELECT, 0);
	uint16_t size = inw(v->io + L_QUEUE_SIZE);
	/* The legacy interface cannot shrink a queue: take it as it is. */
	if (size < 3 || size > 32768 || !(ring = alloc_ring(v, size)))
		return false;
	outl(v->io + L_QUEUE_PFN, ring / PAGE_SIZE);
	v->flush = features & F_FLUSH;
	v->blk.readonly = features & F_RO;
	if (features & F_SIZE_MAX)
		v->max_sectors = MIN(v->max_sectors,
		    config32(v, CFG_SIZE_MAX) / SECTOR_SIZE);
	return true;
}

/* Map the structure a virtio capability describes. */
static volatile void *map_cap(const struct pci_dev *dev, uint8_t cap)
{
	uint8_t bar = pci_read(dev, cap + 4) & 0xff;
	uint32_t off = pci_read(dev, cap + 8), len = pci_read(dev, cap + 12);
	uintptr_t base;

	if (bar > 5 || !(base = pci_bar(dev, bar)) ||
	    off + len > pci_bar_size(dev, bar))
		return NULL;
	return ioremap(base + off, len);
}

static bool modern_setup(struct vblk *v, const struct pci_dev *dev,
    uint32_t want)
{
	uint8_t cap = 0, notify_cap = 0;
	volatile uint8_t *notify = NULL;

	while ((cap = pci_next_cap(dev, 0x09, cap))) {
		switch ((pci_read(dev, cap) >> 24) & 0xff) {
		case CAP_COMMON:
			if (!v->common)
				v->common = map_cap(dev, cap);
			break;
		case CAP_NOTIFY:
			if (!notify) {
				notify = map_cap(dev, cap);
				notify_cap = cap;
			}
			break;
		case CAP_DEVICE:
			if (!v->device)
				v->device = map_cap(dev, cap);
			break;
		}
	}
	if (!v->common || !notify || !v->device)
		return false;

	set_status(v, 0);
	for (int i = 0; i < 1000 && get_status(v); i++)
		udelay(100);
	set_status(v, S_ACKNOWLEDGE | S_DRIVER);
	set_common32(v, C_DFSELECT, 1);
	if (!(common32(v, C_DF) & F_VERSION_1))
		return false;
	set_common32(v, C_DFSELECT, 0);
	uint32_t features = common32(v, C_DF) & want;
	set_common32(v, C_GFSELECT, 0);
	set_common32(v, C_GF, features);
	set_common32(v, C_GFSELECT, 1);
	set_common32(v, C_GF, F_VERSION_1);
	set_status(v, S_ACKNOWLEDGE | S_DRIVER | S_FEATURES_OK);
	if (!(get_status(v) & S_FEATURES_OK))
		return false;

	set_common16(v, C_Q_SELECT, 0);
	uint16_t size = *(volatile uint16_t *)(v->common + C_Q_SIZE);
	uintptr_t ring;
	if (size < 3)
		return false;
	/* Split queue sizes are powers of two, so halving keeps them so. */
	while (size > MAX_QUEUE)
		size /= 2;
	if (!(ring = alloc_ring(v, size)))
		return false;
	set_common16(v, C_Q_SIZE, size);
	set_common64(v, C_Q_DESC, ring);
	set_common64(v, C_Q_DRIVER, V2P(v->avail));
	set_common64(v, C_Q_DEVICE, V2P((void *)v->used));
	set_common16(v, C_Q_ENABLE, 1);

	uint16_t off = *(volatile uint16_t *)(v->common + C_Q_NOTIFY_OFF);
	uint32_t mult = pci_read(dev, notify_cap + 16);
	v->notify = (volatile uint16_t *)(notify + off * mult);
	v->flush = features & F_FLUSH;
	v->blk.readonly = features & F_RO;
	if (features & F_SIZE_MAX)
		v->max_sectors = MIN(v->max_sectors,
		    config32(v, CFG_SIZE_MAX) / SECTOR_SIZE);
	return true;
}

/* Send a request of a header, an optional data buffer and a status byte. */
static int request(struct vblk *v, uint32_t type, uint64_t sector, void *buf,
    size_t len, bool write)
{
	int n = 0;

	if (v->dead)
		return -EIO;
	v->req->type = type;
	v->req->sector = sector;
	v->req->status = 0xff;
	v->desc[n] = (struct vring_desc){ V2P(v->req), 16, DESC_NEXT, n + 1 };
	n++;
	if (len) {
		v->desc[n] = (struct vring_desc){ V2P(buf), len,
		    DESC_NEXT | (write ? 0 : DESC_WRITE), n + 1 };
		n++;
	}
	v->desc[n] = (struct vring_desc){ V2P(&v->req->status), 1,
	    DESC_WRITE, 0 };
	v->avail->ring[v->avail->idx % v->qsize] = 0;
	barrier();
	v->avail->idx++;
	barrier();
	if (v->modern)
		*v->notify = 0;
	else
		outw(v->io + L_QUEUE_NOTIFY, 0);

	for (unsigned i = 0; v->used->idx == v->used_idx; i++) {
		if (i == T_REQUEST * 100) {
			/* The descriptors still belong to the device. */
			printk("%s: request timed out; device disabled\n",
			    v->blk.name);
			v->dead = true;
			return -EIO;
		}
		udelay(10);
	}
	barrier();
	v->used_idx++;
	return v->req->status == 0 ? 0 : -EIO;
}

static int vblk_rw(struct blkdev *d, uint64_t lba, unsigned count, void *buf,
    bool write)
{
	struct vblk *v = d->priv;
	char *b = buf;
	int err = 0;

	while (count && !err) {
		unsigned n = MIN(count, v->max_sectors);
		err = request(v, write ? REQ_OUT : REQ_IN, lba, b,
		    n * SECTOR_SIZE, write);
		lba += n;
		count -= n;
		b += n * SECTOR_SIZE;
	}
	/* Nothing above the driver flushes, so a write is done when stored. */
	if (write && !err && v->flush)
		err = request(v, REQ_FLUSH, 0, NULL, 0, false);
	return err;
}

static void probe(const struct pci_dev *dev)
{
	static int n;
	struct vblk *v;
	uintptr_t pa;
	bool ok;

	if (!(v = kzalloc(sizeof(*v))))
		return;
	if (!(pa = pmm_alloc())) {
		kfree(v);
		return;
	}
	v->req = P2V(pa);
	v->max_sectors = MAX_SECTORS;
	snprintf(v->blk.name, sizeof(v->blk.name), "vd%c", 'a' + n);
	pci_enable(dev);
	pci_intx_off(dev);
	if (dev->device == DEV_MODERN) {
		v->modern = true;
		ok = modern_setup(v, dev, F_SIZE_MAX | F_RO | F_FLUSH);
	} else {
		/* Start again from a reset, then say a driver is here. */
		v->io = pci_iobar(dev, 0);
		ok = v->io != 0;
		if (ok) {
			set_status(v, 0);
			set_status(v, S_ACKNOWLEDGE | S_DRIVER);
			ok = legacy_setup(v, F_SIZE_MAX | F_RO | F_FLUSH);
		}
	}
	if (!ok || v->max_sectors == 0) {
		printk("virtio-blk at %02x:%02x.%x: setup failed, skipped\n",
		    dev->bus, dev->slot, dev->func);
		if (v->common || v->io)
			set_status(v, get_status(v) | S_FAILED);
		/* The device may hold the ring's address: leave it be. */
		pmm_free(pa);
		kfree(v);
		return;
	}
	set_status(v, get_status(v) | S_DRIVER_OK);
	v->blk.nsectors = capacity(v);
	v->blk.rw = vblk_rw;
	v->blk.priv = v;
	v->blk.model = "Virtio block device";
	n++;
	blk_register(&v->blk);
}

static void match(const struct pci_dev *dev, void *arg)
{
	if (dev->vendor == VIRTIO_VENDOR &&
	    (dev->device == DEV_LEGACY || dev->device == DEV_MODERN))
		probe(dev);
}

void virtio_blk_init(void)
{
	pci_foreach(match, NULL);
}
