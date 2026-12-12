/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_PCI_H
#define _LKPI_LINUX_PCI_H

#include <linux/types.h>
#include <linux/device.h>
#include <linux/mod_devicetable.h>
struct pci_dev {
	struct device dev;
	unsigned short vendor, device, subsystem_vendor, subsystem_device;
	unsigned int class;
	u8 revision;
	struct pci_bus *bus;
	unsigned int devfn;
};
struct pci_bus {
	int number;
	struct pci_bus *parent;
};
#define to_pci_dev(n) container_of(n, struct pci_dev, dev)
#define PCI_SLOT(devfn) (((devfn) >> 3) & 0x1f)
#define PCI_FUNC(devfn) ((devfn) & 0x07)
static inline int pci_domain_nr(struct pci_bus *bus) { return 0; }
static inline const char *pci_name(const struct pci_dev *pdev) { return dev_name(&pdev->dev); }
#define PCI_BASE_CLASS_DISPLAY 0x03
#define PCI_CLASS_DISPLAY_VGA 0x0300
#endif
