/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_SWIOTLB_H
#define _LKPI_LINUX_SWIOTLB_H

#include <linux/types.h>
struct device;
struct io_tlb_pool;
static inline struct io_tlb_pool *swiotlb_find_pool(struct device *dev, phys_addr_t paddr) { return NULL; }
static inline bool is_swiotlb_buffer(struct device *dev, phys_addr_t paddr) { return false; }
#endif
