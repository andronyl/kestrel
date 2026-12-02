/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * PCI configuration space through I/O ports 0xcf8/0xcfc ("mechanism 1"),
 * which every PC chipset since the mid-1990s provides: finding devices
 * by ID or class, their base address registers, and turning them on.
 */
#include <pci.h>
#include <x86.h>

#define CONFIG_ADDRESS	0xcf8
#define CONFIG_DATA	0xcfc

static uint32_t address(uint8_t bus, uint8_t slot, uint8_t func, uint8_t reg)
{
	return 0x80000000u | (uint32_t)bus << 16 | (uint32_t)slot << 11 |
	    (uint32_t)func << 8 | (reg & 0xfc);
}

static uint32_t read_at(uint8_t bus, uint8_t slot, uint8_t func, uint8_t reg)
{
	outl(CONFIG_ADDRESS, address(bus, slot, func, reg));
	return inl(CONFIG_DATA);
}

uint32_t pci_read(const struct pci_dev *d, uint8_t reg)
{
	return read_at(d->bus, d->slot, d->func, reg);
}

void pci_write(const struct pci_dev *d, uint8_t reg, uint32_t val)
{
	outl(CONFIG_ADDRESS, address(d->bus, d->slot, d->func, reg));
	outl(CONFIG_DATA, val);
}

static void fill(struct pci_dev *d, uint8_t bus, uint8_t slot, uint8_t func,
    uint32_t id)
{
	uint32_t class = read_at(bus, slot, func, 8);

	*d = (struct pci_dev){
		.bus = bus, .slot = slot, .func = func,
		.vendor = id & 0xffff, .device = id >> 16,
		.class = class >> 24, .subclass = (class >> 16) & 0xff,
		.progif = (class >> 8) & 0xff,
		.irq = read_at(bus, slot, func, 0x3c) & 0xff,
	};
}

/*
 * Brute force over every bus, slot and function: fast enough at boot.
 * Functions 1-7 are only looked at in multifunction devices.
 */
void pci_foreach(void (*fn)(const struct pci_dev *d, void *arg), void *arg)
{
	for (unsigned bus = 0; bus < 256; bus++) {
		for (unsigned slot = 0; slot < 32; slot++) {
			for (unsigned func = 0; func < 8; func++) {
				uint32_t id = read_at(bus, slot, func, 0);
				if ((id & 0xffff) == 0xffff) {
					if (func == 0)
						break;	/* no device in slot */
					continue;
				}
				struct pci_dev d;
				fill(&d, bus, slot, func, id);
				fn(&d, arg);
				if (func == 0 &&
				    !(read_at(bus, slot, 0, 0x0c) & 0x800000))
					break;	/* single function */
			}
		}
	}
}

struct search {
	uint16_t	vendor, device;
	int		class, subclass, progif;
	int		n;
	bool		found;
	struct pci_dev	*out;
};

static void match(const struct pci_dev *d, void *arg)
{
	struct search *s = arg;

	if (s->found)
		return;
	if (s->class >= 0) {
		if (d->class != s->class || d->subclass != s->subclass ||
		    (s->progif >= 0 && d->progif != s->progif))
			return;
	} else if (d->vendor != s->vendor || d->device != s->device) {
		return;
	}
	if (s->n-- == 0) {
		*s->out = *d;
		s->found = true;
	}
}

bool pci_find(uint16_t vendor, uint16_t device, struct pci_dev *out)
{
	struct search s = { vendor, device, -1, -1, -1, 0, false, out };

	pci_foreach(match, &s);
	return s.found;
}

bool pci_find_class(uint8_t class, uint8_t subclass, uint8_t progif, int n,
    struct pci_dev *out)
{
	struct search s = { 0, 0, class, subclass,
	    progif == 0xff ? -1 : progif, n, false, out };

	pci_foreach(match, &s);
	return s.found;
}

void pci_enable(const struct pci_dev *d)
{
	uint32_t cmd = pci_read(d, 0x04);

	/* I/O space, memory space, bus master; interrupts left as they are. */
	pci_write(d, 0x04, (cmd & 0xffff) | 0x7);
}

void pci_intx_off(const struct pci_dev *d)
{
	pci_write(d, 0x04, (pci_read(d, 0x04) & 0xffff) | 0x400);
}

/* The capability list, if the status register says there is one. */
uint8_t pci_next_cap(const struct pci_dev *d, uint8_t id, uint8_t prev)
{
	uint8_t off;

	if (prev)
		off = (pci_read(d, prev) >> 8) & 0xfc;
	else if (pci_read(d, 0x04) & (0x10u << 16))
		off = pci_read(d, 0x34) & 0xfc;
	else
		return 0;
	/* A bound on the walk, in case the list loops. */
	for (int i = 0; off && i < 48; i++) {
		if ((pci_read(d, off) & 0xff) == id)
			return off;
		off = (pci_read(d, off) >> 8) & 0xfc;
	}
	return 0;
}

uint16_t pci_iobar(const struct pci_dev *d, int n)
{
	uint32_t bar = pci_read(d, 0x10 + 4 * n);

	return (bar & 1) ? bar & 0xfffc : 0;
}

/* Size a BAR by writing all ones and reading back the mask. */
size_t pci_bar_size(const struct pci_dev *d, int n)
{
	uint8_t reg = 0x10 + 4 * n;
	uint32_t old = pci_read(d, reg);

	pci_write(d, reg, 0xffffffff);
	uint32_t mask = pci_read(d, reg) & ((old & 1) ? ~0x3u : ~0xfu);
	pci_write(d, reg, old);
	if (old & 1)
		mask |= 0xffff0000;
	return mask ? ~mask + 1 : 0;
}

/*
 * The address of a memory BAR: 0 for an I/O BAR, or for a 64-bit one the
 * firmware put above 4 GiB, out of reach without PAE.
 */
uintptr_t pci_bar(const struct pci_dev *d, int n)
{
	uint32_t bar = pci_read(d, 0x10 + 4 * n);

	if (bar & 1)
		return 0;
	if ((bar & 0x6) == 0x4 && n < 5 && pci_read(d, 0x14 + 4 * n))
		return 0;
	return bar & ~0xfu;
}
