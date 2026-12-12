/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_PAGE_REF_H
#define _LKPI_LINUX_PAGE_REF_H
#include <linux/atomic.h>
#include <linux/mm_types.h>
static inline int page_ref_count(const struct page *page) { return atomic_read(&page->_refcount); }
static inline int page_count(const struct page *page) { return page_ref_count(page); }
static inline void set_page_count(struct page *page, int v) { atomic_set(&page->_refcount, v); }
#endif
