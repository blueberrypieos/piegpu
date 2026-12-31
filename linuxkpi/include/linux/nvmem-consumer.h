/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_NVMEM_CONSUMER_H
#define _LKPI_LINUX_NVMEM_CONSUMER_H
#include <linux/types.h>
#include <linux/errno.h>
struct device;
static inline int nvmem_cell_read_variable_le_u32(struct device *dev, const char *name, u32 *value) { return -ENOENT; }
#endif
