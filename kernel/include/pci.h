/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _PCI_H
#define _PCI_H

#include <kernel.h>

struct pci_dev {
	uint8_t		bus, slot, func;
	uint16_t	vendor, device;
	uint8_t		class, subclass, progif;
	uint8_t		irq;		/* legacy interrupt line */
};

#define PCI_CLASS_DISPLAY	0x03

uint32_t pci_read(const struct pci_dev *d, uint8_t reg);
void pci_write(const struct pci_dev *d, uint8_t reg, uint32_t val);
bool pci_find(uint16_t vendor, uint16_t device, struct pci_dev *out);
uintptr_t pci_bar(const struct pci_dev *d, int n);
uint16_t pci_iobar(const struct pci_dev *d, int n);
size_t pci_bar_size(const struct pci_dev *d, int n);
/* The nth device of a class (progif 0xff: any), in bus order. */
bool pci_find_class(uint8_t class, uint8_t subclass, uint8_t progif, int n,
    struct pci_dev *out);
/* Let the device decode memory and I/O and master the bus (DMA). */
void pci_enable(const struct pci_dev *d);
/* Keep the device off its INTx line, for drivers that poll. */
void pci_intx_off(const struct pci_dev *d);
/* Offset of the next capability with this ID after prev (0: the first). */
uint8_t pci_next_cap(const struct pci_dev *d, uint8_t id, uint8_t prev);
/* Call fn for every function present. */
void pci_foreach(void (*fn)(const struct pci_dev *d, void *arg), void *arg);

#define PCI_CLASS_STORAGE	0x01
#define PCI_CLASS_NETWORK	0x02
#define PCI_CLASS_MULTIMEDIA	0x04
#define PCI_CLASS_BRIDGE	0x06
#define PCI_CLASS_SERIAL	0x0c

#endif
