/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */

#ifndef _LKPI_ASM_IO_H
#define _LKPI_ASM_IO_H
#include <linux/types.h>
#include <linux/compiler.h>
#include <asm/barrier.h>
#include <asm/page.h>
#include <lkpi/darwin.h>
#include <asm/byteorder.h>
static inline u8 __raw_readb(const volatile void __iomem *addr) { return (u8)lkpi_darwin_io_read(addr, 1); }
static inline u16 __raw_readw(const volatile void __iomem *addr) { return (u16)lkpi_darwin_io_read(addr, 2); }
static inline u32 __raw_readl(const volatile void __iomem *addr) { return (u32)lkpi_darwin_io_read(addr, 4); }
static inline u64 __raw_readq(const volatile void __iomem *addr) { return (u64)lkpi_darwin_io_read(addr, 8); }
static inline void __raw_writeb(u8 v, volatile void __iomem *addr) { lkpi_darwin_io_write(v, addr, 1); }
static inline void __raw_writew(u16 v, volatile void __iomem *addr) { lkpi_darwin_io_write(v, addr, 2); }
static inline void __raw_writel(u32 v, volatile void __iomem *addr) { lkpi_darwin_io_write(v, addr, 4); }
static inline void __raw_writeq(u64 v, volatile void __iomem *addr) { lkpi_darwin_io_write(v, addr, 8); }
#define readb_relaxed(c) __raw_readb(c)
#define readw_relaxed(c) __raw_readw(c)
#define readl_relaxed(c) __raw_readl(c)
#define readq_relaxed(c) __raw_readq(c)
#define writeb_relaxed(v, c) __raw_writeb(v, c)
#define writew_relaxed(v, c) __raw_writew(v, c)
#define writel_relaxed(v, c) __raw_writel(v, c)
#define writeq_relaxed(v, c) __raw_writeq(v, c)
#define readb(c) ({ u8 __v = __raw_readb(c); dma_rmb(); __v; })
#define readw(c) ({ u16 __v = __raw_readw(c); dma_rmb(); __v; })
#define readl(c) ({ u32 __v = __raw_readl(c); dma_rmb(); __v; })
#define readq(c) ({ u64 __v = __raw_readq(c); dma_rmb(); __v; })
#define writeb(v, c) ({ dma_wmb(); __raw_writeb((v), (c)); })
#define writew(v, c) ({ dma_wmb(); __raw_writew((v), (c)); })
#define writel(v, c) ({ dma_wmb(); __raw_writel((v), (c)); })
#define writeq(v, c) ({ dma_wmb(); __raw_writeq((v), (c)); })
#define ioread8(c) readb(c)
#define ioread16(c) readw(c)
#define ioread32(c) readl(c)
#define ioread64(c) readq(c)
#define ioread32be(c) be32_to_cpu((__force __be32)readl(c))
#define iowrite32be(v, c) writel((__force u32)cpu_to_be32(v), c)
#define iowrite8(v, c) writeb(v, c)
#define iowrite16(v, c) writew(v, c)
#define iowrite32(v, c) writel(v, c)
#define iowrite64(v, c) writeq(v, c)
void memcpy_fromio(void *to, const volatile void __iomem *from, size_t count);
void memcpy_toio(volatile void __iomem *to, const void *from, size_t count);
void memset_io(volatile void __iomem *dst, int c, size_t count);
#endif
