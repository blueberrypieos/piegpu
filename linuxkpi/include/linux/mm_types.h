/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_MM_TYPES_H
#define _LKPI_LINUX_MM_TYPES_H
#include <linux/types.h>
#include <linux/list.h>
#include <linux/rwsem.h>
#include <linux/spinlock.h>
#include <linux/atomic.h>
#include <linux/mm_types_task.h>
#include <linux/completion.h>
#include <asm/page.h>

struct lkpi_page_range;
struct page {
	unsigned long flags;
	atomic_t _refcount;
	atomic_t _mapcount;
	void *lkpi_va;
	phys_addr_t lkpi_pa;
	unsigned int lkpi_order;
	unsigned long private;
	struct address_space *mapping;
	pgoff_t index;
	struct list_head lru;
	struct lkpi_page_range *lkpi_range;
	struct hlist_node lkpi_hash;
};
struct folio {
	struct page page;
};
#define page_folio(p) ((struct folio *)(p))
#define folio_page(f, n) (&(f)->page + (n))
#define folio_file_page(f, idx) (&(f)->page)
typedef unsigned long vm_flags_t;
struct vm_area_struct;
struct mm_struct {
	struct rw_semaphore mmap_lock;
	atomic_t mm_users;
};
struct vm_fault;
struct vm_operations_struct {
	void (*open)(struct vm_area_struct *area);
	void (*close)(struct vm_area_struct *area);
	int (*may_split)(struct vm_area_struct *area, unsigned long addr);
	vm_fault_t (*fault)(struct vm_fault *vmf);
	vm_fault_t (*huge_fault)(struct vm_fault *vmf, unsigned int order);
	vm_fault_t (*page_mkwrite)(struct vm_fault *vmf);
	vm_fault_t (*pfn_mkwrite)(struct vm_fault *vmf);
	int (*access)(struct vm_area_struct *vma, unsigned long addr, void *buf, int len, int write);
	const char *(*name)(struct vm_area_struct *vma);
};
struct vm_area_struct {
	unsigned long vm_start, vm_end;
	unsigned long vm_pgoff;
	union {
		const vm_flags_t vm_flags;
		vm_flags_t __vm_flags;
	};
	pgprot_t vm_page_prot;
	const struct vm_operations_struct *vm_ops;
	void *vm_private_data;
	struct file *vm_file;
	struct mm_struct *vm_mm;

	int lkpi_kind;
	void *lkpi_memory;
	u64 lkpi_offset;
	phys_addr_t lkpi_phys;
};
#define LKPI_VMA_NONE	0
#define LKPI_VMA_MEMORY	1
#define LKPI_VMA_PHYS	2
#define LKPI_VMA_PAGEABLE 3
#endif
