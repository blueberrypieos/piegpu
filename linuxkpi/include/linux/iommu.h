/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef LKPI_IOMMU_H
#define LKPI_IOMMU_H
#include <linux/types.h>
#include <linux/bug.h>
#define IOMMU_READ (1U << 0)
#define IOMMU_WRITE (1U << 1)
#define IOMMU_CACHE (1U << 2)
#define IOMMU_NOEXEC (1U << 3)
#define IOMMU_MMIO (1U << 4)
#define IOMMU_PRIV (1U << 5)
#define IOMMU_DIRTY_NO_CLEAR 1U
struct iommu_iotlb_gather { bool queued; };
struct iommu_dirty_bitmap;
static inline bool iommu_iotlb_gather_queued(struct iommu_iotlb_gather *g) { return g->queued; }
static inline void iommu_dirty_bitmap_record(struct iommu_dirty_bitmap *bitmap, unsigned long address, size_t size)
{
    (void)bitmap; (void)address; (void)size; BUG();
}
#endif
