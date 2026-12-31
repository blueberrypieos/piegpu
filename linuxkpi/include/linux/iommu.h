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
#define IOMMU_FAULT_READ 0
#define IOMMU_FAULT_WRITE 1
struct iommu_iotlb_gather { bool queued; };
struct device;
struct sg_table;
struct iommu_domain_geometry {
	u64 aperture_start, aperture_end;
	bool force_aperture;
};
struct iommu_domain {
	struct iommu_domain_geometry geometry;
};
typedef int (*iommu_fault_handler_t)(struct iommu_domain *domain, struct device *dev,
    unsigned long address, int flags, void *argument);
enum iommu_cap { IOMMU_CAP_CACHE_COHERENCY };
bool device_iommu_mapped(struct device *dev);
static inline bool device_iommu_capable(struct device *dev, enum iommu_cap cap) { return false; }
struct iommu_domain *iommu_paging_domain_alloc(struct device *dev);
void iommu_domain_free(struct iommu_domain *domain);
int iommu_set_pgtable_quirks(struct iommu_domain *domain, unsigned long quirks);
int iommu_attach_device(struct iommu_domain *domain, struct device *dev);
void iommu_detach_device(struct iommu_domain *domain, struct device *dev);
ssize_t iommu_map_sgtable(struct iommu_domain *domain, unsigned long address, struct sg_table *table, int prot);
size_t iommu_unmap(struct iommu_domain *domain, unsigned long address, size_t size);
void iommu_flush_iotlb_all(struct iommu_domain *domain);
void iommu_set_fault_handler(struct iommu_domain *domain, iommu_fault_handler_t handler, void *argument);
struct iommu_dirty_bitmap;
static inline bool iommu_iotlb_gather_queued(struct iommu_iotlb_gather *g) { return g->queued; }
static inline void iommu_dirty_bitmap_record(struct iommu_dirty_bitmap *bitmap, unsigned long address, size_t size)
{
    (void)bitmap; (void)address; (void)size; BUG();
}
#endif
