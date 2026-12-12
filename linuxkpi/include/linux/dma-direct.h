/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_DMA_DIRECT_H
#define _LKPI_LINUX_DMA_DIRECT_H

#include <linux/dma-mapping.h>
#include <linux/swiotlb.h>
dma_addr_t phys_to_dma(struct device *dev, phys_addr_t paddr);
phys_addr_t dma_to_phys(struct device *dev, dma_addr_t dma_addr);
#endif
