/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * PCI configuration space through I/O ports 0xcf8/0xcfc ("mechanism 1"),
 * which every PC chipset since the mid-1990s provides.  Enough to find a
 * device and read its base address registers.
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

/* Brute force over every bus, slot and function: fast enough at boot. */
bool pci_find(uint16_t vendor, uint16_t device, struct pci_dev *out)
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
				if ((id & 0xffff) != vendor || id >> 16 != device)
					continue;
				uint32_t class = read_at(bus, slot, func, 8);
				*out = (struct pci_dev){
					.bus = bus, .slot = slot, .func = func,
					.vendor = vendor, .device = device,
					.class = class >> 24,
					.subclass = (class >> 16) & 0xff,
				};
				return true;
			}
		}
	}
	return false;
}

/* The address of a memory BAR (I/O BARs are not wanted here). */
uintptr_t pci_bar(const struct pci_dev *d, int n)
{
	uint32_t bar = pci_read(d, 0x10 + 4 * n);

	if (bar & 1)
		return 0;
	return bar & ~0xfu;
}
