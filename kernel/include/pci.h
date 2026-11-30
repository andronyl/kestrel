/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _PCI_H
#define _PCI_H

#include <kernel.h>

struct pci_dev {
	uint8_t		bus, slot, func;
	uint16_t	vendor, device;
	uint8_t		class, subclass;
};

#define PCI_CLASS_DISPLAY	0x03

uint32_t pci_read(const struct pci_dev *d, uint8_t reg);
void pci_write(const struct pci_dev *d, uint8_t reg, uint32_t val);
bool pci_find(uint16_t vendor, uint16_t device, struct pci_dev *out);
uintptr_t pci_bar(const struct pci_dev *d, int n);

#endif
