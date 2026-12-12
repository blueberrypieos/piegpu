/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */

#ifndef _LKPI_LINUX_OF_ADDRESS_H
#define _LKPI_LINUX_OF_ADDRESS_H
#include <linux/of.h>
#include <linux/ioport.h>
#include <linux/platform_device.h>

int of_address_to_resource(struct device_node *dev, int index, struct resource *r);
void __iomem *of_iomap(struct device_node *node, int index);
#endif
