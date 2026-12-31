/*
 * SPDX-License-Identifier: BSD-2-Clause
 * Copyright (c) 2026 The Blueberry Pie OS Authors
 */

#include <linux/kernel.h>
#include "gpud_gpu_memory.h"
#include <linux/dma-mapping.h>
#include <linux/scatterlist.h>
#include <linux/mm.h>
#include <linux/of.h>
#include <linux/slab.h>
#include <linux/spinlock.h>
#include <lkpi/darwin.h>
#include <lkpi/lkpi.h>

struct lkpi_dma_alloc {
	struct lkpi_page_range range;
	struct list_head entry;
	void *md;
	void *display;
	size_t size;
	bool wc;
};
static LIST_HEAD(lkpi_dma_allocs);
static DEFINE_SPINLOCK(lkpi_dma_lock);

#define LKPI_DMA_KEEP_SIZE (4UL << 20)
static struct lkpi_dma_alloc *lkpi_dma_kept;

static struct lkpi_dma_alloc *
dma_find(const void *cpu_addr)
{
	struct lkpi_dma_alloc *a, *found = NULL;
	spin_lock(&lkpi_dma_lock);
	list_for_each_entry(a, &lkpi_dma_allocs, entry)
		if ((const char *)cpu_addr >= (const char *)a->range.va &&
		    (const char *)cpu_addr < (const char *)a->range.va + a->size) {
			found = a;
			break;
		}
	spin_unlock(&lkpi_dma_lock);
	return found;
}

static void *
dma_service(struct device *dev)
{
	if (dev == NULL)
		return NULL;
	return dev->lkpi_dma_service ? dev->lkpi_dma_service : dev->lkpi_service;
}

static dma_addr_t
lkpi_dma_addr(struct device *dev, phys_addr_t pa)
{
	u64 bus;
	void *service = dma_service(dev);
	if (!lkpi_darwin_dma_address(service, pa, &bus))
		return DMA_MAPPING_ERROR;
	return bus;
}

static dma_addr_t
lkpi_dma_range(struct device *dev, phys_addr_t pa, size_t len)
{
	dma_addr_t first = lkpi_dma_addr(dev, pa);
	if (first == DMA_MAPPING_ERROR || len <= 1)
		return first;
	dma_addr_t last = lkpi_dma_addr(dev, pa + len - 1);
	return last != DMA_MAPPING_ERROR && last - first == len - 1 ? first : DMA_MAPPING_ERROR;
}

dma_addr_t
phys_to_dma(struct device *dev, phys_addr_t paddr)
{
	return lkpi_dma_addr(dev, paddr);
}

phys_addr_t
dma_to_phys(struct device *dev, dma_addr_t dma_addr)
{
	u64 pa;
	void *service = dma_service(dev);
	if (!lkpi_darwin_cpu_address(service, dma_addr, &pa))
		return (phys_addr_t)-1;
	return pa;
}

static void
lkpi_dma_release(struct lkpi_dma_alloc *a)
{
	if (a->display)
		lkpi_darwin_display_free(a->display);
	else
		lkpi_darwin_dma_free(a->md);
}

static bool
lkpi_dma_keeps(struct device *dev, size_t size)
{
	return size == LKPI_DMA_KEEP_SIZE && dma_service(dev) && dev->of_node &&
	    (of_device_is_compatible(dev->of_node, "brcm,2711-v3d") ||
	    of_device_is_compatible(dev->of_node, "brcm,2712-v3d"));
}

static struct lkpi_dma_alloc *
lkpi_dma_take_kept(struct device *dev, size_t size)
{
	struct lkpi_dma_alloc *a = NULL;
	if (!lkpi_dma_keeps(dev, size))
		return NULL;
	spin_lock(&lkpi_dma_lock);
	if (lkpi_dma_kept && lkpi_dma_kept->size == size) {
		a = lkpi_dma_kept;
		lkpi_dma_kept = NULL;
	}
	spin_unlock(&lkpi_dma_lock);
	if (a) {
		memset(a->range.va, 0, size);
		wmb();
	}
	return a;
}

static bool
lkpi_dma_keep(struct device *dev, struct lkpi_dma_alloc *a)
{
	bool kept = false;
	if (!lkpi_dma_keeps(dev, a->size))
		return false;
	spin_lock(&lkpi_dma_lock);
	if (!lkpi_dma_kept) {
		lkpi_dma_kept = a;
		kept = true;
	}
	spin_unlock(&lkpi_dma_lock);
	return kept;
}

void
lkpi_dma_drop_kept(void)
{
	spin_lock(&lkpi_dma_lock);
	struct lkpi_dma_alloc *a = lkpi_dma_kept;
	lkpi_dma_kept = NULL;
	spin_unlock(&lkpi_dma_lock);
	if (a) {
		lkpi_dma_release(a);
		kfree(a);
	}
}

void *
dma_alloc_attrs(struct device *dev, size_t size, dma_addr_t *dma_handle, gfp_t flag, unsigned long attrs)
{
	size = LKPI_USER_PAGE_ALIGN(size);
	unsigned long npages = size >> PAGE_SHIFT;
	void *va;
	struct lkpi_dma_alloc *a = lkpi_dma_take_kept(dev, size);
	if (a) {
		va = a->range.va;
		goto have_memory;
	}
	a = kzalloc(sizeof(*a) + npages * sizeof(struct page), GFP_KERNEL);
	if (a == NULL)
		return NULL;

	if (dma_service(dev)) {
		u64 mask = dev->coherent_dma_mask ? dev->coherent_dma_mask : ~0ULL;
		if (dev->lkpi_dma_reach)
			mask = min_t(u64, mask, dev->lkpi_dma_reach);
		a->wc = (attrs & DMA_ATTR_WRITE_COMBINE) != 0;
		if (dev->of_node && (of_device_is_compatible(dev->of_node, "brcm,2711-v3d") ||
		    of_device_is_compatible(dev->of_node, "brcm,2712-v3d") || of_device_is_compatible(dev->of_node, "arm,mali-bifrost") ||
		    of_device_is_compatible(dev->of_node, "arm,mali-valhall-jm")))
			a->md = lkpi_darwin_gpu_alloc(size, gpud_gpu_dma_mask(), &va);
		else {
			if (a->wc && dev->lkpi_dma_reach)
				a->md = lkpi_darwin_display_alloc(size, mask, &va, &a->display);
			if (a->md == NULL)
				a->md = lkpi_darwin_dma_alloc_contig(size, mask, a->wc, &va);
		}
	} else {
		a->md = lkpi_darwin_dma_alloc(size, &va);
	}
	if (a->md == NULL) {
		if (!(attrs & DMA_ATTR_NO_WARN))
			dev_warn(dev, "no memory for a %zu-byte DMA buffer\n", size);
		kfree(a);
		return NULL;
	}
	a->wc = true;
	a->size = size;
	a->range.va = va;
	a->range.npages = npages;
	a->range.pages = (struct page *)(a + 1);
	a->range.md = a->md;
	a->range.uncached = a->wc;
have_memory:
	for (unsigned long i = 0; i < npages; i++) {
		struct page *pg = &a->range.pages[i];
		pg->lkpi_va = (char *)va + (i << PAGE_SHIFT);
		pg->lkpi_pa = lkpi_darwin_md_phys(a->md, i << PAGE_SHIFT);
		atomic_set(&pg->_refcount, 1);
	}

	dma_addr_t handle = lkpi_dma_range(dev, a->range.pages[0].lkpi_pa, size);
	if (handle == DMA_MAPPING_ERROR) {
		dev_err(dev, "a %zu-byte DMA buffer at %#llx, which its DMA does not reach: refused\n", size,
		    (unsigned long long)a->range.pages[0].lkpi_pa);
		lkpi_dma_release(a);
		kfree(a);
		return NULL;
	}

	if (dev && dev->lkpi_dma_reach && !dev->lkpi_dma_told) {
		dev->lkpi_dma_told = true;
		dev_info(dev, "first DMA buffer: %zu bytes at %#llx, bus address %#llx%s\n", size,
		    (unsigned long long)a->range.pages[0].lkpi_pa, (unsigned long long)handle,
		    a->display ? ", from the display pool" : "");
	}
	spin_lock(&lkpi_dma_lock);
	list_add(&a->entry, &lkpi_dma_allocs);
	spin_unlock(&lkpi_dma_lock);
	lkpi_page_range_add(&a->range);
	if (dma_handle)
		*dma_handle = handle;
	return va;
}

void
dma_free_attrs(struct device *dev, size_t size, void *cpu_addr, dma_addr_t dma_handle, unsigned long attrs)
{
	if (cpu_addr == NULL)
		return;
	struct lkpi_dma_alloc *a = dma_find(cpu_addr);
	if (a == NULL || a->range.va != cpu_addr) {
		pr_err("dma_free of %p: not allocated here\n", cpu_addr);
		return;
	}
	spin_lock(&lkpi_dma_lock);
	list_del(&a->entry);
	spin_unlock(&lkpi_dma_lock);
	lkpi_page_range_del(&a->range);
	if (lkpi_dma_keep(dev, a))
		return;
	lkpi_dma_release(a);
	kfree(a);
}

void *
dma_alloc_noncoherent(struct device *dev, size_t size, dma_addr_t *dma_handle, enum dma_data_direction dir, gfp_t gfp)
{
	return dma_alloc_attrs(dev, size, dma_handle, gfp, 0);
}

void
dma_free_noncoherent(struct device *dev, size_t size, void *vaddr, dma_addr_t dma_handle, enum dma_data_direction dir)
{
	dma_free_attrs(dev, size, vaddr, dma_handle, 0);
}

int
dma_mmap_attrs(struct device *dev, struct vm_area_struct *vma, void *cpu_addr, dma_addr_t dma_addr,
    size_t size, unsigned long attrs)
{
	struct lkpi_dma_alloc *a = dma_find(cpu_addr);
	unsigned long off = vma->vm_pgoff << PAGE_SHIFT;
	if (a == NULL)
		return -ENXIO;
	size_t base = (char *)cpu_addr - (char *)a->range.va;
	if (off + (vma->vm_end - vma->vm_start) > a->size - base)
		return -ENXIO;
	vma->lkpi_kind = LKPI_VMA_MEMORY;
	vma->lkpi_memory = a->md;
	vma->lkpi_offset = base + off;

	vma->vm_page_prot = a->wc ? pgprot_writecombine(PAGE_KERNEL) : PAGE_KERNEL;
	return 0;
}

int
dma_mmap_pages(struct device *dev, struct vm_area_struct *vma, size_t size, struct page *page)
{
	return dma_mmap_attrs(dev, vma, page_address(page), 0, size, 0);
}

int
dma_get_sgtable_attrs(struct device *dev, struct sg_table *sgt, void *cpu_addr, dma_addr_t dma_addr,
    size_t size, unsigned long attrs)
{
	struct lkpi_dma_alloc *a = dma_find(cpu_addr);
	if (a == NULL)
		return -ENXIO;
	size_t first = ((char *)cpu_addr - (char *)a->range.va) >> PAGE_SHIFT;
	unsigned int n = PAGE_ALIGN(size) >> PAGE_SHIFT;
	struct page **pages = kmalloc_array(n, sizeof(*pages), GFP_KERNEL);
	if (pages == NULL)
		return -ENOMEM;
	for (unsigned int i = 0; i < n; i++)
		pages[i] = &a->range.pages[first + i];
	int ret = sg_alloc_table_from_pages_segment(sgt, pages, n, 0, size, UINT_MAX, GFP_KERNEL);
	kfree(pages);
	return ret;
}

static void
lkpi_dma_sync_page(struct page *pg, unsigned int offset, unsigned int len)
{
	if (pg->lkpi_range && pg->lkpi_range->uncached)
		return;
	lkpi_darwin_cache_flush_phys(page_to_phys(pg) + offset, len);
}

static void
lkpi_dma_sync_sg(struct scatterlist *sgl, int nents)
{
	struct scatterlist *sg;
	int i;
	for_each_sg(sgl, sg, nents, i) {
		struct page *pg = sg_page(sg);
		unsigned int off = sg->offset, len = sg->length;
		if (pg == NULL)
			continue;

		if (!(pg->lkpi_range && pg->lkpi_range->uncached))
			lkpi_darwin_cache_flush_phys(page_to_phys(pg) + off, len);
	}
}

int
dma_map_sg_attrs(struct device *dev, struct scatterlist *sgl, int nents, enum dma_data_direction dir, unsigned long attrs)
{
	struct scatterlist *sg;
	int i;
	for_each_sg(sgl, sg, nents, i) {
		sg->dma_address = lkpi_dma_range(dev, sg_phys(sg), sg->length);
		sg_dma_len(sg) = sg->length;
		if (sg->dma_address == DMA_MAPPING_ERROR) {

			dev_err(dev, "DMA does not reach %#llx-%#llx (segment %d of %d): mapping refused\n",
			    (unsigned long long)sg_phys(sg), (unsigned long long)(sg_phys(sg) + sg->length - 1),
			    i, nents);
			return 0;
		}
	}
	if (!(attrs & DMA_ATTR_SKIP_CPU_SYNC))
		lkpi_dma_sync_sg(sgl, nents);
	return nents;
}

void
dma_unmap_sg_attrs(struct device *dev, struct scatterlist *sg, int nents, enum dma_data_direction dir, unsigned long attrs)
{
	if (!(attrs & DMA_ATTR_SKIP_CPU_SYNC) && dir != DMA_TO_DEVICE)
		lkpi_dma_sync_sg(sg, nents);
}

int
dma_map_sgtable(struct device *dev, struct sg_table *sgt, enum dma_data_direction dir, unsigned long attrs)
{
	int nents = dma_map_sg_attrs(dev, sgt->sgl, sgt->orig_nents, dir, attrs);
	if (nents <= 0)
		return -EIO;
	sgt->nents = nents;
	return 0;
}

void
dma_unmap_sgtable(struct device *dev, struct sg_table *sgt, enum dma_data_direction dir, unsigned long attrs)
{
	dma_unmap_sg_attrs(dev, sgt->sgl, sgt->orig_nents, dir, attrs);
}

dma_addr_t
dma_map_page_attrs(struct device *dev, struct page *page, size_t offset, size_t size,
    enum dma_data_direction dir, unsigned long attrs)
{
	dma_addr_t addr = lkpi_dma_range(dev, page->lkpi_pa + offset, size);
	if (addr == DMA_MAPPING_ERROR) {
		dev_err(dev, "DMA does not reach %#llx-%#llx: mapping refused\n",
		    (unsigned long long)(page->lkpi_pa + offset), (unsigned long long)(page->lkpi_pa + offset + size - 1));
		return addr;
	}
	if (!(attrs & DMA_ATTR_SKIP_CPU_SYNC))
		lkpi_dma_sync_page(page, offset, size);
	return addr;
}

void
dma_unmap_page_attrs(struct device *dev, dma_addr_t addr, size_t size, enum dma_data_direction dir, unsigned long attrs)
{
	if (!(attrs & DMA_ATTR_SKIP_CPU_SYNC) && dir != DMA_TO_DEVICE) {
		phys_addr_t pa = dma_to_phys(dev, addr);
		if (pa != (phys_addr_t)-1) {
			struct page *pg = lkpi_pfn_to_page(pa >> PAGE_SHIFT);
			if (pg == NULL || !(pg->lkpi_range && pg->lkpi_range->uncached))
				lkpi_darwin_cache_flush_phys(pa, size);
		}
	}
}

void
dma_sync_sgtable_for_cpu(struct device *dev, struct sg_table *sgt, enum dma_data_direction dir)
{
	if (dir != DMA_TO_DEVICE)
		lkpi_dma_sync_sg(sgt->sgl, sgt->orig_nents);
}

void
dma_sync_sgtable_for_device(struct device *dev, struct sg_table *sgt, enum dma_data_direction dir)
{
	lkpi_dma_sync_sg(sgt->sgl, sgt->orig_nents);
}

void
dma_sync_single_for_cpu(struct device *dev, dma_addr_t addr, size_t size, enum dma_data_direction dir)
{
	phys_addr_t pa = dma_to_phys(dev, addr);
	if (dir != DMA_TO_DEVICE && pa != (phys_addr_t)-1)
		lkpi_darwin_cache_flush_phys(pa, size);
}

void
dma_sync_single_for_device(struct device *dev, dma_addr_t addr, size_t size, enum dma_data_direction dir)
{
	phys_addr_t pa = dma_to_phys(dev, addr);
	if (pa != (phys_addr_t)-1)
		lkpi_darwin_cache_flush_phys(pa, size);
}

int
sg_alloc_table(struct sg_table *table, unsigned int nents, gfp_t gfp_mask)
{
	memset(table, 0, sizeof(*table));
	if (nents == 0)
		return -EINVAL;
	struct scatterlist *sgl = kcalloc(nents, sizeof(*sgl), gfp_mask);
	if (sgl == NULL)
		return -ENOMEM;
	sg_init_table(sgl, nents);
	table->sgl = sgl;
	table->nents = table->orig_nents = nents;
	return 0;
}

void
sg_free_table(struct sg_table *table)
{
	kfree(table->sgl);
	table->sgl = NULL;
	table->nents = table->orig_nents = 0;
}

void
sg_init_table(struct scatterlist *sgl, unsigned int nents)
{
	memset(sgl, 0, sizeof(*sgl) * nents);
	sg_init_marker(sgl, nents);
}

int
sg_nents(struct scatterlist *sg)
{
	int nents;
	for (nents = 0; sg; sg = sg_next(sg))
		nents++;
	return nents;
}

static int lkpi_sg_adjacent(struct page *first,struct page *next)
{
    u64 a,b;
    return first->lkpi_pa<=~0ULL-PAGE_SIZE && next->lkpi_pa==first->lkpi_pa+PAGE_SIZE &&
        lkpi_darwin_dma_address(NULL,first->lkpi_pa,&a) && lkpi_darwin_dma_address(NULL,next->lkpi_pa,&b) &&
        a<=~0ULL-PAGE_SIZE && b==a+PAGE_SIZE;
}
int
sg_alloc_table_from_pages_segment(struct sg_table *sgt, struct page **pages, unsigned int n_pages,
    unsigned int offset, unsigned long size, unsigned int max_segment, gfp_t gfp_mask)
{
    if (!pages || !n_pages || !size || offset>=PAGE_SIZE || max_segment<PAGE_SIZE ||
        size>((unsigned long)n_pages<<PAGE_SHIFT)-offset) return -EINVAL;
    n_pages=(size+offset+PAGE_SIZE-1)>>PAGE_SHIFT;
	unsigned int chunks = 0,run=0,limit=max_segment>>PAGE_SHIFT;
	for (unsigned int i = 0; i < n_pages; i++) {
		if (i == 0 || run==limit || !lkpi_sg_adjacent(pages[i-1],pages[i])) { chunks++; run=0; }
        run++;
    }
	int ret = sg_alloc_table(sgt, chunks, gfp_mask);
	if (ret)
		return ret;
	struct scatterlist *sg = sgt->sgl;
	unsigned int i = 0;
	while (i < n_pages) {
		unsigned int j = i + 1;
		while (j < n_pages && j-i<limit && lkpi_sg_adjacent(pages[j-1],pages[j]))
			j++;
		unsigned long len = min_t(unsigned long, size, ((unsigned long)(j - i) << PAGE_SHIFT) - offset);
		sg_set_page(sg, pages[i], len, offset);
		size -= len;
		offset = 0;
		sg = sg_next(sg);
		i = j;
	}
	return 0;
}

static int
sg_page_count(struct scatterlist *sg)
{
	return PAGE_ALIGN(sg->offset + sg->length) >> PAGE_SHIFT;
}

void
__sg_page_iter_start(struct sg_page_iter *piter, struct scatterlist *sglist, unsigned int nents,
    unsigned long pgoffset)
{
	piter->__pg_advance = 0;
	piter->__nents = nents;
	piter->sg = sglist;
	piter->sg_pgoffset = pgoffset;
}

bool
__sg_page_iter_next(struct sg_page_iter *piter)
{
	if (!piter->__nents || !piter->sg)
		return false;
	piter->sg_pgoffset += piter->__pg_advance;
	piter->__pg_advance = 1;
	while (piter->sg_pgoffset >= (unsigned long)sg_page_count(piter->sg)) {
		piter->sg_pgoffset -= sg_page_count(piter->sg);
		piter->sg = sg_next(piter->sg);
		if (!--piter->__nents || !piter->sg)
			return false;
	}
	return true;
}

static int
sg_dma_page_count(struct scatterlist *sg)
{
	return PAGE_ALIGN(sg->offset + sg_dma_len(sg)) >> PAGE_SHIFT;
}

bool
__sg_page_iter_dma_next(struct sg_dma_page_iter *dma_iter)
{
	struct sg_page_iter *piter = &dma_iter->base;
	if (!piter->__nents || !piter->sg)
		return false;
	piter->sg_pgoffset += piter->__pg_advance;
	piter->__pg_advance = 1;
	while (piter->sg_pgoffset >= (unsigned long)sg_dma_page_count(piter->sg)) {
		piter->sg_pgoffset -= sg_dma_page_count(piter->sg);
		piter->sg = sg_next(piter->sg);
		if (!--piter->__nents || !piter->sg)
			return false;
	}
	return true;
}

pgprot_t
vm_get_page_prot(vm_flags_t vm_flags)
{
	return PAGE_KERNEL;
}

int
remap_pfn_range(struct vm_area_struct *vma, unsigned long addr, unsigned long pfn, unsigned long size, pgprot_t prot)
{
	if (addr != vma->vm_start || size != vma->vm_end - vma->vm_start)
		return -EINVAL;
	vma->lkpi_kind = LKPI_VMA_PHYS;
	vma->lkpi_phys = (phys_addr_t)pfn << PAGE_SHIFT;
	vma->vm_page_prot = prot;
	return 0;
}

int
vm_insert_page(struct vm_area_struct *vma, unsigned long addr, struct page *page)
{
	return -EOPNOTSUPP;
}

int
vm_map_pages(struct vm_area_struct *vma, struct page **pages, unsigned long num)
{

	if (num == 0)
		return -ENXIO;
	struct lkpi_dma_alloc *a = dma_find(pages[0]->lkpi_va);
	if (a == NULL)
		return -EOPNOTSUPP;
	return dma_mmap_attrs(NULL, vma, pages[0]->lkpi_va, 0, num << PAGE_SHIFT, 0);
}

vm_fault_t
vmf_insert_pfn(struct vm_area_struct *vma, unsigned long addr, unsigned long pfn)
{
	if (addr != vma->vm_start || vma->lkpi_kind != LKPI_VMA_NONE)
		return VM_FAULT_SIGBUS;
	struct page *pg = lkpi_pfn_to_page(pfn);
	struct lkpi_page_range *r = pg ? pg->lkpi_range : NULL;
	if (r == NULL || r->md == NULL)
		return VM_FAULT_SIGBUS;
	unsigned long first = pg - r->pages;
	if (first + vma_pages(vma) > r->npages)
		return VM_FAULT_SIGBUS;
	vma->lkpi_kind = r->pageable ? LKPI_VMA_PAGEABLE : LKPI_VMA_MEMORY;
	vma->lkpi_memory = r->md;
	vma->lkpi_offset = (u64)first << PAGE_SHIFT;
	return VM_FAULT_NOPAGE;
}

vm_fault_t
vmf_insert_pfn_prot(struct vm_area_struct *vma, unsigned long addr, unsigned long pfn, pgprot_t pgprot)
{
	vm_fault_t r = vmf_insert_pfn(vma, addr, pfn);
	if (r == VM_FAULT_NOPAGE)
		vma->vm_page_prot = pgprot;
	return r;
}

vm_fault_t
vmf_insert_mixed(struct vm_area_struct *vma, unsigned long addr, unsigned long pfn)
{
	return VM_FAULT_SIGBUS;
}
