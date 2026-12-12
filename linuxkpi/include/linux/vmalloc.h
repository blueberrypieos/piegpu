/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_VMALLOC_H
#define _LKPI_LINUX_VMALLOC_H
#include <linux/slab.h>
struct page;
#define vmalloc(size) kmalloc(size, GFP_KERNEL)
#define vzalloc(size) kzalloc(size, GFP_KERNEL)
#define vmalloc_array(n, size) kmalloc_array(n, size, GFP_KERNEL)
#define vcalloc(n, size) kcalloc(n, size, GFP_KERNEL)
#define __vmalloc(size, gfp) kmalloc(size, gfp)
#define vfree(p) kfree(p)
#define VM_MAP 0x4
#define VM_IOREMAP 0x1
#define VM_USERMAP 0x8
void *vmap(struct page **pages, unsigned int count, unsigned long flags, pgprot_t prot);
void vunmap(const void *addr);
void *vmap_pfn(unsigned long *pfns, unsigned int count, pgprot_t prot);
bool is_vmalloc_addr(const void *x);
struct page *vmalloc_to_page(const void *addr);
#endif
