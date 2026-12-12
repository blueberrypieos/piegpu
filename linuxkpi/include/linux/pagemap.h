/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_PAGEMAP_H
#define _LKPI_LINUX_PAGEMAP_H
#include <linux/mm.h>
#include <linux/fs.h>
#include <linux/highmem.h>
#include <linux/pagevec.h>
#define read_mapping_page(m, i, f) ((struct page *)ERR_PTR(-ENODEV))
#endif
