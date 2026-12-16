/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_MM_H
#define _LKPI_LINUX_MM_H
#include <linux/types.h>
#include <linux/errno.h>
#include <linux/gfp.h>
#include <linux/mm_types.h>
#include <linux/mmzone.h>
#include <linux/kernel.h>
#include <linux/sched.h>
#include <linux/slab.h>
#include <linux/err.h>
#include <linux/pgtable.h>
#include <linux/overflow.h>
#include <linux/sizes.h>
#include <linux/page_ref.h>
#include <linux/rbtree.h>
#include <linux/fs.h>
#include <asm/page.h>
#include <linux/uaccess.h>

#define VM_BUG_ON(c) BUG_ON(c)
#define VM_BUG_ON_PAGE(c, p) BUG_ON(c)
#define VM_BUG_ON_FOLIO(c, f) BUG_ON(c)
#define VM_WARN_ON(c) WARN_ON(c)
#define VM_WARN_ON_ONCE(c) WARN_ON_ONCE(c)
#define VM_WARN_ON_ONCE_PAGE(c, p) WARN_ON_ONCE(c)
#define VM_WARN_ONCE(c, f...) WARN_ONCE(c, f)

#define VM_NONE		0x00000000
#define VM_READ		0x00000001
#define VM_WRITE	0x00000002
#define VM_EXEC		0x00000004
#define VM_SHARED	0x00000008
#define VM_MAYREAD	0x00000010
#define VM_MAYWRITE	0x00000020
#define VM_MAYEXEC	0x00000040
#define VM_MAYSHARE	0x00000080
#define VM_GROWSDOWN	0x00000100
#define VM_PFNMAP	0x00000400
#define VM_LOCKED	0x00002000
#define VM_IO		0x00004000
#define VM_SEQ_READ	0x00008000
#define VM_RAND_READ	0x00010000
#define VM_DONTCOPY	0x00020000
#define VM_DONTEXPAND	0x00040000
#define VM_ACCOUNT	0x00100000
#define VM_NORESERVE	0x00200000
#define VM_HUGETLB	0x00400000
#define VM_SYNC		0x00800000
#define VM_WIPEONFORK	0x02000000
#define VM_DONTDUMP	0x04000000
#define VM_MIXEDMAP	0x10000000
#define VM_HUGEPAGE	0x20000000
#define VM_NOHUGEPAGE	0x40000000
#define VM_MERGEABLE	0x80000000

static inline void vm_flags_init(struct vm_area_struct *vma, vm_flags_t flags) { vma->__vm_flags = flags; }
static inline void vm_flags_reset(struct vm_area_struct *vma, vm_flags_t flags) { vma->__vm_flags = flags; }
static inline void vm_flags_set(struct vm_area_struct *vma, vm_flags_t flags) { vma->__vm_flags |= flags; }
static inline void vm_flags_clear(struct vm_area_struct *vma, vm_flags_t flags) { vma->__vm_flags &= ~flags; }
static inline void vm_flags_mod(struct vm_area_struct *vma, vm_flags_t set, vm_flags_t clear)
{ vma->__vm_flags = (vma->__vm_flags | set) & ~clear; }
static inline bool is_cow_mapping(vm_flags_t flags) { return (flags & (VM_SHARED | VM_MAYWRITE)) == VM_MAYWRITE; }
static inline unsigned long vma_pages(const struct vm_area_struct *vma) { return (vma->vm_end - vma->vm_start) >> PAGE_SHIFT; }
pgprot_t vm_get_page_prot(vm_flags_t vm_flags);
static inline void vma_set_page_prot(struct vm_area_struct *vma) { vma->vm_page_prot = vm_get_page_prot(vma->vm_flags); }

#define VM_FAULT_OOM	((__force vm_fault_t)0x000001)
#define VM_FAULT_SIGBUS	((__force vm_fault_t)0x000002)
#define VM_FAULT_MAJOR	((__force vm_fault_t)0x000004)
#define VM_FAULT_HWPOISON ((__force vm_fault_t)0x000010)
#define VM_FAULT_SIGSEGV ((__force vm_fault_t)0x000040)
#define VM_FAULT_NOPAGE	((__force vm_fault_t)0x000100)
#define VM_FAULT_LOCKED	((__force vm_fault_t)0x000200)
#define VM_FAULT_RETRY	((__force vm_fault_t)0x000400)
#define VM_FAULT_FALLBACK ((__force vm_fault_t)0x000800)
#define VM_FAULT_ERROR	(VM_FAULT_OOM | VM_FAULT_SIGBUS | VM_FAULT_SIGSEGV | VM_FAULT_HWPOISON)
#define FAULT_FLAG_WRITE 0x01
struct vm_fault {
	struct vm_area_struct *vma;
	pgoff_t pgoff;
	unsigned long address;
	unsigned int flags;
	struct page *page;
};
static inline vm_fault_t vmf_error(int err) { return err == -ENOMEM ? VM_FAULT_OOM : VM_FAULT_SIGBUS; }

int remap_pfn_range(struct vm_area_struct *vma, unsigned long addr, unsigned long pfn, unsigned long size, pgprot_t prot);
#define io_remap_pfn_range remap_pfn_range
int vm_insert_page(struct vm_area_struct *vma, unsigned long addr, struct page *page);
vm_fault_t vmf_insert_pfn(struct vm_area_struct *vma, unsigned long addr, unsigned long pfn);
vm_fault_t vmf_insert_pfn_prot(struct vm_area_struct *vma, unsigned long addr, unsigned long pfn, pgprot_t pgprot);
vm_fault_t vmf_insert_mixed(struct vm_area_struct *vma, unsigned long addr, unsigned long pfn);
void vma_set_file(struct vm_area_struct *vma, struct file *file);
int vm_map_pages(struct vm_area_struct *vma, struct page **pages, unsigned long num);
void unmap_mapping_range(struct address_space *mapping, loff_t const holebegin, loff_t const holelen, int even_cows);
static inline void zap_vma_ptes(struct vm_area_struct *vma, unsigned long address, unsigned long size) { }

struct page *lkpi_pfn_to_page(unsigned long pfn);
#define pfn_to_page(pfn) lkpi_pfn_to_page(pfn)
static inline unsigned long page_to_pfn(const struct page *page) { return page->lkpi_pa >> PAGE_SHIFT; }
#define page_to_phys(page) ((page)->lkpi_pa)
#define phys_to_page(pa) pfn_to_page((pa) >> PAGE_SHIFT)
void *lkpi_map_page(const struct page *page, bool pin);
void lkpi_unmap_page(const struct page *page);
static inline void *page_address(const struct page *page)
{
	return page->lkpi_va ? page->lkpi_va : lkpi_map_page(page, true);
}
#define lowmem_page_address page_address
struct page *lkpi_virt_to_page(const void *addr);
#define virt_to_page(addr) lkpi_virt_to_page(addr)
#define virt_addr_valid(addr) true
#define pfn_valid(pfn) true
#define page_to_virt(page) page_address(page)
#define nth_page(page, n) ((page) + (n))
static inline bool page_range_contiguous(const struct page *page, unsigned long nr_pages)
{ return nr_pages <= 1 || page[nr_pages - 1].lkpi_pa == page->lkpi_pa + ((phys_addr_t)(nr_pages - 1) << PAGE_SHIFT); }
#define folio_address(f) page_address(&(f)->page)
#define folio_pfn(f) page_to_pfn(&(f)->page)
#define folio_nr_pages(f) 1L
#define folio_size(f) PAGE_SIZE
#define folio_get(f) get_page(&(f)->page)
#define folio_put(f) put_page(&(f)->page)
#define folio_mark_dirty(f) true
#define folio_mark_accessed(f) do { } while (0)
#define folio_lock(f) do { } while (0)
#define folio_unlock(f) do { } while (0)
#define folio_test_dirty(f) false
#define folio_test_large(f) false
#define folio_order(f) 0
static inline gfp_t mapping_gfp_constraint(struct address_space *mapping, gfp_t gfp_mask) { return gfp_mask; }
static inline void get_page(struct page *page) { atomic_inc(&page->_refcount); }
void put_page(struct page *page);
#define set_page_dirty(p) do { } while (0)
#define set_page_dirty_lock(p) do { } while (0)
#define mark_page_accessed(p) do { } while (0)
#define SetPageReserved(p) do { } while (0)
#define ClearPageReserved(p) do { } while (0)
static inline unsigned long totalram_pages(void) { return (1UL << 30) >> PAGE_SHIFT; }
struct sysinfo;
void si_meminfo(struct sysinfo *val);
#define FOLL_WRITE 0x01
#define FOLL_LONGTERM 0x100
static inline int pin_user_pages_fast(unsigned long start, int nr_pages, unsigned int gup_flags, struct page **pages) { return -EOPNOTSUPP; }
static inline void unpin_user_pages(struct page **pages, unsigned long npages) { }
static inline int get_user_pages_fast(unsigned long start, int nr_pages, unsigned int gup_flags, struct page **pages) { return -EOPNOTSUPP; }
#define mmap_read_lock(mm) do { } while (0)
#define mmap_read_unlock(mm) do { } while (0)
#define mmap_write_lock(mm) do { } while (0)
#define mmap_write_unlock(mm) do { } while (0)
#define mmap_assert_locked(mm) do { } while (0)
#define find_vma(mm, addr) ((struct vm_area_struct *)NULL)
#define vma_lookup(mm, addr) ((struct vm_area_struct *)NULL)
static inline bool want_init_on_free(void) { return false; }
#define page_size(p) (PAGE_SIZE << (p)->lkpi_order)
#define compound_order(p) ((p)->lkpi_order)
#endif
