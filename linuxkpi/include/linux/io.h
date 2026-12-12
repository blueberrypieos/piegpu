/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */

#ifndef _LKPI_LINUX_IO_H
#define _LKPI_LINUX_IO_H
#include <linux/types.h>
#include <linux/err.h>
#include <linux/sizes.h>
#include <linux/init.h>
#include <asm/io.h>
#include <asm/page.h>

void __iomem *ioremap(phys_addr_t offset, size_t size);
void __iomem *ioremap_wc(phys_addr_t offset, size_t size);
void __iomem *ioremap_np(phys_addr_t offset, size_t size);
#define ioremap_uc ioremap
#define ioremap_cache(o, s) ((void __iomem *)memremap(o, s, MEMREMAP_WB))
void iounmap(volatile void __iomem *addr);
enum {
	MEMREMAP_WB = 1 << 0,
	MEMREMAP_WT = 1 << 1,
	MEMREMAP_WC = 1 << 2,
	MEMREMAP_ENC = 1 << 3,
	MEMREMAP_DEC = 1 << 4,
};
void *memremap(resource_size_t offset, size_t size, unsigned long flags);
void memunmap(void *addr);
struct device;
void __iomem *devm_ioremap(struct device *dev, resource_size_t offset, resource_size_t size);
void __iomem *devm_ioremap_wc(struct device *dev, resource_size_t offset, resource_size_t size);
#define devm_ioremap_uc devm_ioremap
void devm_iounmap(struct device *dev, void __iomem *addr);
void *devm_memremap(struct device *dev, resource_size_t offset, size_t size, unsigned long flags);
void devm_memunmap(struct device *dev, void *addr);
static inline int arch_phys_wc_add(unsigned long base, unsigned long size) { return 0; }
static inline void arch_phys_wc_del(int handle) { }
static inline int devm_arch_phys_wc_add(struct device *dev, unsigned long base, unsigned long size) { return 0; }
static inline int arch_io_reserve_memtype_wc(resource_size_t base, resource_size_t size) { return 0; }
static inline void arch_io_free_memtype_wc(resource_size_t base, resource_size_t size) { }
static inline int devm_arch_io_reserve_memtype_wc(struct device *dev, resource_size_t start, resource_size_t size) { return 0; }
static inline void __iowrite32_copy(void __iomem *to, const void *from, size_t count)
{ if (count > (size_t)-1 / 4) __builtin_trap(); lkpi_darwin_io_copy(to, from, count * 4, 1, 0); }
static inline void __ioread32_copy(void *to, const void __iomem *from, size_t count)
{ if (count > (size_t)-1 / 4) __builtin_trap(); lkpi_darwin_io_copy(to, from, count * 4, 0, 0); }
#endif
