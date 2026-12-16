/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_HIGHMEM_H
#define _LKPI_LINUX_HIGHMEM_H
#include <linux/mm.h>
#include <linux/uaccess.h>
#include <linux/vmalloc.h>
static inline void *kmap(struct page *page) { return lkpi_map_page(page, false); }
static inline void kunmap(struct page *page) { lkpi_unmap_page(page); }
static inline void *kmap_atomic(struct page *page) { return kmap(page); }
#define kunmap_atomic(addr) vunmap(addr)
static inline void *kmap_local_page(struct page *page) { return kmap(page); }
#define kunmap_local(addr) vunmap(addr)
static inline void *kmap_local_folio(struct folio *folio, size_t offset)
{
	void *base = kmap(&folio->page);
	return base ? (char *)base + offset : NULL;
}
static inline void clear_highpage(struct page *page)
{
	void *base = kmap(page);
	if (WARN_ON(!base))
		return;
	memset(base, 0, PAGE_SIZE);
	kunmap(page);
}
#define flush_dcache_page(p) do { } while (0)
#endif
