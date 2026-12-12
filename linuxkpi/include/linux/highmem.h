/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_HIGHMEM_H
#define _LKPI_LINUX_HIGHMEM_H
#include <linux/mm.h>
#include <linux/uaccess.h>
static inline void *kmap(struct page *page) { return page_address(page); }
static inline void kunmap(struct page *page) { }
static inline void *kmap_atomic(struct page *page) { return page_address(page); }
#define kunmap_atomic(addr) do { (void)(addr); } while (0)
static inline void *kmap_local_page(struct page *page) { return page_address(page); }
#define kunmap_local(addr) do { (void)(addr); } while (0)
static inline void *kmap_local_folio(struct folio *folio, size_t offset) { return (char *)page_address(&folio->page) + offset; }
static inline void clear_highpage(struct page *page) { memset(page_address(page), 0, PAGE_SIZE); }
#define flush_dcache_page(p) do { } while (0)
#endif
