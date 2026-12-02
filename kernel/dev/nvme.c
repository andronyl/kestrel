/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * NVMe controllers (PCI class 01:08:02): solid-state disks on PCI
 * Express, and the NVMe controllers VirtualBox and QEMU emulate.
 *
 * Bringing a controller up means resetting it, giving it an admin queue
 * pair, and through that asking what it is and which namespaces it has,
 * then creating one I/O queue pair that every namespace shares.  Each
 * active namespace with 512-byte blocks becomes a disk, nvme0n1, nvme0n2,
 * ...  The block layer is synchronous, so there is never more than one
 * command outstanding: the driver writes it to the submission queue,
 * rings the doorbell and polls the completion queue's phase bit, with
 * the controller's interrupts masked.
 *
 * Data moves by DMA straight to and from the caller's buffer, which is
 * physically contiguous (the kernel maps memory linearly).  The first
 * PRP entry may start anywhere in a page; a transfer that runs over two
 * pages lists the rest of its pages in a PRP list page.
 */
#include <blk.h>
#include <mm.h>
#include <pci.h>
#include <x86.h>

#include <abi/errno.h>

/* Controller registers */
#define REG_CAP		0x00		/* 64 bits */
#define REG_VS		0x08
#define REG_INTMS	0x0c
#define REG_CC		0x14
#define REG_CSTS	0x1c
#define REG_AQA		0x24
#define REG_ASQ		0x28		/* 64 bits */
#define REG_ACQ		0x30		/* 64 bits */
#define REG_DOORBELLS	0x1000

#define CC_EN		(1u << 0)
#define CC_IOSQES	(6u << 16)	/* 64-byte submission entries */
#define CC_IOCQES	(4u << 20)	/* 16-byte completion entries */
#define CSTS_RDY	(1u << 0)
#define CSTS_CFS	(1u << 1)	/* fatal status */

/* Admin commands */
#define ADM_CREATE_SQ	0x01
#define ADM_CREATE_CQ	0x05
#define ADM_IDENTIFY	0x06

/* NVM commands */
#define NVM_FLUSH	0x00
#define NVM_WRITE	0x01
#define NVM_READ	0x02

#define CNS_NAMESPACE	0
#define CNS_CONTROLLER	1
#define CNS_ACTIVE_NS	2

struct sqe {
	uint8_t		opcode, flags;
	uint16_t	cid;
	uint32_t	nsid;
	uint64_t	reserved;
	uint64_t	mptr;
	uint64_t	prp1, prp2;
	uint32_t	cdw10, cdw11, cdw12, cdw13, cdw14, cdw15;
};

struct cqe {
	uint32_t	result, reserved;
	uint16_t	sq_head, sq_id;
	uint16_t	cid;
	uint16_t	status;		/* bit 0 is the phase tag */
};

#define QUEUE_SIZE	64		/* a page of submission entries */
#define ADMIN_SIZE	16
#define MAX_SECTORS	2048		/* 1 MiB: 257 pages, one PRP list */

#define T_COMMAND	30000		/* ms for any command */

struct queue {
	struct sqe	*sq;
	volatile struct cqe *cq;
	volatile uint32_t *sq_tail_db, *cq_head_db;
	uint16_t	size, tail, head, cid;
	uint8_t		phase;		/* of entries not yet seen */
};

struct nvme_ctrl {
	volatile uint32_t *regs;
	int		n;		/* nvme<n> */
	unsigned	stride;		/* between doorbells, in bytes */
	struct queue	admin, io;
	void		*page;		/* identify data, bounce buffer */
	uint64_t	*prp;		/* the PRP list page */
	unsigned	max_sectors;
	bool		cache;		/* a volatile write cache: flush it */
	bool		dead;		/* stopped answering; nothing more sent */
	char		model[41];
};

struct nvme_ns {
	struct blkdev	blk;
	struct nvme_ctrl *c;
	uint32_t	nsid;
};

static uint32_t rd(struct nvme_ctrl *c, unsigned reg)
{
	return c->regs[reg / 4];
}

static void wr(struct nvme_ctrl *c, unsigned reg, uint32_t val)
{
	c->regs[reg / 4] = val;
}

/* 64-bit registers, low half first, as 32-bit hosts write them. */
static void wr64(struct nvme_ctrl *c, unsigned reg, uint64_t val)
{
	wr(c, reg, val);
	wr(c, reg + 4, val >> 32);
}

static bool wait_ready(struct nvme_ctrl *c, bool ready, unsigned ms)
{
	for (unsigned i = 0; i <= ms * 100; i++) {
		uint32_t csts = rd(c, REG_CSTS);
		if (csts == 0xffffffff || (ready && (csts & CSTS_CFS)))
			return false;
		if (!!(csts & CSTS_RDY) == ready)
			return true;
		udelay(10);
	}
	return false;
}

/* Allocate a zeroed page; its physical address goes in *pa. */
static void *alloc_page(uintptr_t *pa)
{
	if (!(*pa = pmm_alloc()))
		return NULL;
	memset(P2V(*pa), 0, PAGE_SIZE);
	return P2V(*pa);
}

static bool queue_init(struct nvme_ctrl *c, struct queue *q, int qid,
    uint16_t size, uintptr_t *sq_pa, uintptr_t *cq_pa)
{
	if (!(q->sq = alloc_page(sq_pa)))
		return false;
	if (!(q->cq = alloc_page(cq_pa))) {
		pmm_free(*sq_pa);
		return false;
	}
	q->size = size;
	q->phase = 1;
	q->sq_tail_db = c->regs + (REG_DOORBELLS + 2 * qid * c->stride) / 4;
	q->cq_head_db = c->regs + (REG_DOORBELLS + (2 * qid + 1) * c->stride) / 4;
	return true;
}

/* Submit one command and wait for its completion. */
static int submit(struct nvme_ctrl *c, struct queue *q, struct sqe *cmd)
{
	volatile struct cqe *e;

	if (c->dead)
		return -EIO;
	cmd->cid = q->cid++;
	q->sq[q->tail] = *cmd;
	q->tail = (q->tail + 1) % q->size;
	barrier();
	*q->sq_tail_db = q->tail;

	e = &q->cq[q->head];
	for (unsigned i = 0; (e->status & 1) != q->phase; i++) {
		if (i == T_COMMAND * 100) {
			/*
			 * The queues are out of step with the controller now;
			 * getting back would mean resetting it and rebuilding
			 * them.  Give up on it instead.
			 */
			printk("nvme%d: command %02x timed out; controller "
			    "disabled\n", c->n, cmd->opcode);
			c->dead = true;
			return -EIO;
		}
		udelay(10);
	}
	barrier();
	uint16_t status = e->status, cid = e->cid;
	if (++q->head == q->size) {
		q->head = 0;
		q->phase ^= 1;
	}
	*q->cq_head_db = q->head;
	if (cid != cmd->cid || (status & 0xfffe)) {
		printk("nvme%d: command %02x failed, status %03x\n", c->n,
		    cmd->opcode, (status >> 1) & 0x7ff);
		return -EIO;
	}
	return 0;
}

static int identify(struct nvme_ctrl *c, uint8_t cns, uint32_t nsid)
{
	struct sqe cmd = {
		.opcode = ADM_IDENTIFY,
		.nsid = nsid,
		.prp1 = V2P(c->page),
		.cdw10 = cns,
	};

	return submit(c, &c->admin, &cmd);
}

/* Point the command's PRP entries at a transfer of len bytes at pa. */
static void set_prps(struct nvme_ctrl *c, struct sqe *cmd, uintptr_t pa,
    size_t len)
{
	uintptr_t next = ALIGN_DOWN(pa, PAGE_SIZE) + PAGE_SIZE;
	uintptr_t end = pa + len;

	cmd->prp1 = pa;
	if (end <= next) {
		cmd->prp2 = 0;
	} else if (end <= next + PAGE_SIZE) {
		cmd->prp2 = next;
	} else {
		unsigned i = 0;
		for (; next < end; next += PAGE_SIZE)
			c->prp[i++] = next;
		cmd->prp2 = V2P(c->prp);
	}
}

static int nvme_rw(struct blkdev *d, uint64_t lba, unsigned count, void *buf,
    bool write)
{
	struct nvme_ns *ns = d->priv;
	struct nvme_ctrl *c = ns->c;
	/* PRP entries must be dword aligned; anything else goes via bounce. */
	bool bounce = (uintptr_t)buf & 3;
	unsigned max = bounce ? PAGE_SIZE / SECTOR_SIZE : c->max_sectors;
	char *b = buf;
	int err = 0;

	while (count && !err) {
		unsigned n = MIN(count, max);
		size_t len = n * SECTOR_SIZE;
		struct sqe cmd = {
			.opcode = write ? NVM_WRITE : NVM_READ,
			.nsid = ns->nsid,
			.cdw10 = lba,
			.cdw11 = lba >> 32,
			.cdw12 = n - 1,
		};
		if (bounce && write)
			memcpy(c->page, b, len);
		set_prps(c, &cmd, V2P(bounce ? c->page : b), len);
		err = submit(c, &c->io, &cmd);
		if (!err && bounce && !write)
			memcpy(b, c->page, len);
		lba += n;
		count -= n;
		b += len;
	}
	/* Nothing above the driver flushes, so a write is done when stored. */
	if (write && !err && c->cache) {
		struct sqe cmd = { .opcode = NVM_FLUSH, .nsid = ns->nsid };
		err = submit(c, &c->io, &cmd);
	}
	return err;
}

/* Copy a space-padded identify string and trim it. */
static void copy_string(char *dst, const uint8_t *src, size_t len)
{
	memcpy(dst, src, len);
	dst[len] = '\0';
	while (len && (dst[len - 1] == ' ' || dst[len - 1] == '\0'))
		dst[--len] = '\0';
}

static void add_namespace(struct nvme_ctrl *c, uint32_t nsid)
{
	const uint8_t *id = c->page;
	struct nvme_ns *ns;
	uint64_t size;

	if (identify(c, CNS_NAMESPACE, nsid))
		return;
	memcpy(&size, id, sizeof(size));
	if (!size)
		return;			/* not active */
	/* The LBA format in use, of the 16 listed from byte 128. */
	uint32_t lbaf;
	memcpy(&lbaf, id + 128 + 4 * (id[26] & 0x0f), sizeof(lbaf));
	if (((lbaf >> 16) & 0xff) != 9) {
		printk("nvme%dn%u: %u-byte blocks, skipped\n", c->n,
		    (unsigned)nsid, 1u << ((lbaf >> 16) & 0xff));
		return;
	}
	if (!(ns = kzalloc(sizeof(*ns))))
		return;
	ns->c = c;
	ns->nsid = nsid;
	snprintf(ns->blk.name, sizeof(ns->blk.name), "nvme%dn%u", c->n,
	    (unsigned)nsid);
	ns->blk.nsectors = size;
	ns->blk.rw = nvme_rw;
	ns->blk.priv = ns;
	ns->blk.model = c->model;
	blk_register(&ns->blk);
}

/* Reset and enable the controller with an admin queue pair. */
static bool enable(struct nvme_ctrl *c, uint64_t cap)
{
	unsigned timeout = MAX((unsigned)((cap >> 24) & 0xff), 1u) * 500;
	uintptr_t sq, cq;

	if (rd(c, REG_CC) & CC_EN) {
		/* Clearing EN while a reset is under way is not allowed. */
		wait_ready(c, true, timeout);
		wr(c, REG_CC, rd(c, REG_CC) & ~CC_EN);
	}
	if (!wait_ready(c, false, timeout)) {
		printk("nvme%d: controller does not reset\n", c->n);
		return false;
	}
	if (!queue_init(c, &c->admin, 0, ADMIN_SIZE, &sq, &cq))
		return false;
	wr(c, REG_AQA, (ADMIN_SIZE - 1) << 16 | (ADMIN_SIZE - 1));
	wr64(c, REG_ASQ, sq);
	wr64(c, REG_ACQ, cq);
	wr(c, REG_CC, CC_IOCQES | CC_IOSQES | CC_EN);
	if (!wait_ready(c, true, timeout)) {
		printk("nvme%d: controller does not become ready (status "
		    "%x)\n", c->n, rd(c, REG_CSTS));
		return false;
	}
	return true;
}

static bool create_io_queues(struct nvme_ctrl *c, uint16_t size)
{
	uintptr_t sq, cq;

	if (!queue_init(c, &c->io, 1, size, &sq, &cq))
		return false;
	/* Physically contiguous, no interrupts, completion queue 1. */
	struct sqe mkcq = {
		.opcode = ADM_CREATE_CQ,
		.prp1 = cq,
		.cdw10 = (uint32_t)(size - 1) << 16 | 1,
		.cdw11 = 1,
	};
	struct sqe mksq = {
		.opcode = ADM_CREATE_SQ,
		.prp1 = sq,
		.cdw10 = (uint32_t)(size - 1) << 16 | 1,
		.cdw11 = 1u << 16 | 1,
	};
	return submit(c, &c->admin, &mkcq) == 0 &&
	    submit(c, &c->admin, &mksq) == 0;
}

static void ctrl_init(const struct pci_dev *dev, int n)
{
	uintptr_t bar = pci_bar(dev, 0), pa;
	size_t size = pci_bar_size(dev, 0);
	struct nvme_ctrl *c;

	if (!bar || size < REG_DOORBELLS + 0x10) {
		printk("nvme%d: no usable register BAR\n", n);
		return;
	}
	if (!(c = kzalloc(sizeof(*c))))
		return;
	c->n = n;
	pci_enable(dev);
	pci_intx_off(dev);
	if (!(c->regs = ioremap(bar, size)))
		goto fail;

	uint64_t cap = rd(c, REG_CAP) | (uint64_t)rd(c, REG_CAP + 4) << 32;
	c->stride = 4u << ((cap >> 32) & 0xf);
	if (((cap >> 48) & 0xf) != 0 || !((cap >> 37) & 1)) {
		printk("nvme%d: needs larger pages or lacks the NVM command "
		    "set, skipped\n", n);
		goto fail;
	}
	if (REG_DOORBELLS + 4 * c->stride > size)
		goto fail;
	wr(c, REG_INTMS, ~0u);
	if (!enable(c, cap))
		goto fail;
	if (!(c->page = alloc_page(&pa)) || !(c->prp = alloc_page(&pa)))
		goto fail;

	if (identify(c, CNS_CONTROLLER, 0))
		goto fail;
	const uint8_t *id = c->page;
	uint32_t nn;
	copy_string(c->model, id + 24, 40);
	memcpy(&nn, id + 516, sizeof(nn));
	c->cache = id[525] & 1;
	c->max_sectors = MAX_SECTORS;
	if (id[77] && id[77] < 8)	/* MDTS: 2^n pages */
		c->max_sectors = MIN(c->max_sectors,
		    (PAGE_SIZE << id[77]) / SECTOR_SIZE);
	uint32_t vs = rd(c, REG_VS);
	printk("nvme%d: NVMe %u.%u, %s, %u namespaces\n", n, vs >> 16,
	    (vs >> 8) & 0xff, c->model, (unsigned)nn);

	if (!create_io_queues(c, MIN(QUEUE_SIZE, (cap & 0xffff) + 1)))
		goto fail;

	/*
	 * NVMe 1.1 and later list the active namespaces; before that, try
	 * each one.  The list is copied because identifying a namespace
	 * overwrites the page.
	 */
	uint32_t *list = NULL;
	if (vs >= 0x10100 && identify(c, CNS_ACTIVE_NS, 0) == 0 &&
	    (list = kmalloc(PAGE_SIZE)))
		memcpy(list, c->page, PAGE_SIZE);
	if (list) {
		for (unsigned i = 0; i < PAGE_SIZE / 4 && list[i]; i++)
			add_namespace(c, list[i]);
		kfree(list);
	} else {
		for (uint32_t nsid = 1; nsid <= MIN(nn, 1024u); nsid++)
			add_namespace(c, nsid);
	}
	return;

fail:
	/* The controller may still own the queues: leave their pages be. */
	printk("nvme%d: skipped\n", n);
	if (c->regs)
		wr(c, REG_CC, rd(c, REG_CC) & ~CC_EN);
	kfree(c);
}

void nvme_init(void)
{
	struct pci_dev dev;

	for (int n = 0; pci_find_class(PCI_CLASS_STORAGE, 0x08, 0x02, n, &dev);
	    n++)
		ctrl_init(&dev, n);
}
