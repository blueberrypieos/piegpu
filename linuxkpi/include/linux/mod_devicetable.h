/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_MOD_DEVICETABLE_H
#define _LKPI_LINUX_MOD_DEVICETABLE_H
#include <linux/types.h>
struct of_device_id {
	char name[32];
	char type[32];
	char compatible[128];
	const void *data;
};
struct platform_device_id {
	char name[20];
	unsigned long driver_data;
};
struct acpi_device_id {
	u8 id[16];
	unsigned long driver_data;
	u32 cls;
	u32 cls_msk;
};
struct pci_device_id {
	u32 vendor, device, subvendor, subdevice, class, class_mask;
	unsigned long driver_data;
};
struct i2c_device_id {
	char name[20];
	unsigned long driver_data;
};
struct dmi_system_id;
#define PCI_ANY_ID (~0)
#endif
