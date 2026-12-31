/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_GFP_H
#define _LKPI_LINUX_GFP_H
#include <linux/gfp_types.h>
#include <linux/mmzone.h>
struct page;
static inline bool gfpflags_allow_blocking(const gfp_t gfp_flags) { return !!(gfp_flags & __GFP_DIRECT_RECLAIM); }
struct page *alloc_pages(gfp_t gfp, unsigned int order);
#define alloc_page(gfp) alloc_pages(gfp, 0)
static inline struct page *alloc_pages_node(int node, gfp_t gfp, unsigned int order) { return alloc_pages(gfp, order); }
void __free_pages(struct page *page, unsigned int order);
#define __free_page(page) __free_pages((page), 0)
unsigned long __get_free_pages(gfp_t gfp, unsigned int order);
unsigned long get_zeroed_page(gfp_t gfp);
#define __get_free_page(gfp) __get_free_pages((gfp), 0)
void free_pages(unsigned long addr, unsigned int order);
#define free_page(addr) free_pages((addr), 0)
static inline int get_order(unsigned long size)
{
	int order = 0;
	while ((1UL << (PIEDRM_PAGE_SHIFT + order)) < size) order++;
	return order;
}
static inline gfp_t current_gfp_context(gfp_t flags) { return flags; }
#endif
