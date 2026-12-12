/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_OF_DEVICE_H
#define _LKPI_LINUX_OF_DEVICE_H
#include <linux/platform_device.h>
#include <linux/of.h>
const struct of_device_id *of_match_device(const struct of_device_id *matches, const struct device *dev);
#define device_get_match_data(dev) of_device_get_match_data(dev)

int of_dma_configure(struct device *dev, struct device_node *np, bool force_dma);
#endif
