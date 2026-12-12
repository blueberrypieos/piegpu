/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_OF_RESERVED_MEM_H
#define _LKPI_LINUX_OF_RESERVED_MEM_H
#include <linux/of.h>
#include <linux/ioport.h>
static inline int of_reserved_mem_region_to_resource(const struct device_node *np, unsigned int idx, struct resource *res)
{ return -ENODEV; }
static inline int of_reserved_mem_device_init(struct device *dev) { return -ENODEV; }
static inline void of_reserved_mem_device_release(struct device *dev) { }
#endif
