/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_SHMEM_FS_H
#define _LKPI_LINUX_SHMEM_FS_H
#include <linux/fs.h>
#include <linux/mm.h>
#include <linux/pagemap.h>

struct file *shmem_file_setup(const char *name, loff_t size, unsigned long flags);
struct file *shmem_file_setup_with_mnt(struct vfsmount *mnt, const char *name, loff_t size, unsigned long flags);
struct folio *shmem_read_folio_gfp(struct address_space *mapping, pgoff_t index, gfp_t gfp);
static inline struct page *shmem_read_mapping_page_gfp(struct address_space *mapping, pgoff_t index, gfp_t gfp)
{ return (struct page *)shmem_read_folio_gfp(mapping, index, gfp); }
static inline void shmem_truncate_range(struct inode *inode, loff_t start, loff_t end) { }
#endif
