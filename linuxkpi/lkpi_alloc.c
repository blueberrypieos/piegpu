/*
 * SPDX-License-Identifier: BSD-2-Clause
 * Copyright (c) 2026 The Blueberry Pie OS Authors
 */

#include <linux/kernel.h>
#include <linux/slab.h>
#include <linux/vmalloc.h>
#include <linux/mm.h>
#include <linux/gfp.h>
#include <linux/bitmap.h>
#include <linux/spinlock.h>
#include <linux/list.h>
#include <linux/hash.h>
#include <lkpi/darwin.h>
#include <lkpi/lkpi.h>

struct lkpi_kmhdr {
	size_t size;
	size_t magic;
};
#define LKPI_KM_MAGIC 0x6b6d616c6c6f6321UL

void *
lkpi_kmalloc(size_t size, gfp_t flags)
{
	if (size == 0)
		return ZERO_SIZE_PTR;
	if (size > KMALLOC_MAX_SIZE)
		return NULL;
	struct lkpi_kmhdr *h = lkpi_darwin_malloc(size + sizeof(*h), (flags & __GFP_ZERO) != 0);
	if (h == NULL) {
		if (!(flags & __GFP_NOWARN))
			pr_warn("kmalloc of %zu bytes failed\n", size);
		return NULL;
	}
	h->size = size;
	h->magic = LKPI_KM_MAGIC;
	return h + 1;
}

static struct lkpi_kmhdr *
lkpi_kmhdr(const void *p)
{
	struct lkpi_kmhdr *h = (struct lkpi_kmhdr *)p - 1;
	if (h->magic != LKPI_KM_MAGIC)
		panic("kfree/ksize of %p: not kmalloc'ed (or freed twice)", p);
	return h;
}

void
kfree(const void *p)
{
	if (ZERO_OR_NULL_PTR(p))
		return;
	struct lkpi_kmhdr *h = lkpi_kmhdr(p);
	size_t size = h->size;
	lkpi_timer_free_check(p, size);
	h->magic = 0;
	lkpi_darwin_free(h, size + sizeof(*h));
}

void
kfree_sensitive(const void *p)
{
	if (!ZERO_OR_NULL_PTR(p))
		memzero_explicit((void *)p, ksize(p));
	kfree(p);
}

size_t
ksize(const void *p)
{
	if (ZERO_OR_NULL_PTR(p))
		return 0;
	return lkpi_kmhdr(p)->size;
}

void *
lkpi_krealloc(const void *p, size_t size, gfp_t flags)
{
	size_t old = ksize(p);
	if (size == 0) {
		kfree(p);
		return ZERO_SIZE_PTR;
	}
	if (size <= old && !ZERO_OR_NULL_PTR(p))
		return (void *)p;
	void *n = lkpi_kmalloc(size, flags & ~__GFP_ZERO);
	if (n == NULL)
		return NULL;
	if (old)
		memcpy(n, p, old);
	if (flags & __GFP_ZERO)
		memset((char *)n + old, 0, size - old);
	kfree(p);
	return n;
}

struct kmem_cache *
kmem_cache_create_usercopy(const char *name, unsigned int size, unsigned int align,
    slab_flags_t flags, unsigned int useroffset, unsigned int usersize, void (*ctor)(void *))
{
	struct kmem_cache *s = kzalloc(sizeof(*s), GFP_KERNEL);
	if (s == NULL)
		return NULL;
	s->name = name;
	s->size = size;
	s->ctor = ctor;
	return s;
}

void
kmem_cache_destroy(struct kmem_cache *s)
{
	kfree(s);
}

void *
kmem_cache_alloc(struct kmem_cache *s, gfp_t flags)
{
	void *p = kmalloc(s->size, flags);
	if (p && s->ctor)
		s->ctor(p);
	return p;
}

void
kmem_cache_free(struct kmem_cache *s, void *objp)
{
	kfree(objp);
}

unsigned long *
bitmap_alloc(unsigned int nbits, gfp_t flags)
{
	return kmalloc_array(BITS_TO_LONGS(nbits), sizeof(unsigned long), flags);
}

unsigned long *
bitmap_zalloc(unsigned int nbits, gfp_t flags)
{
	return bitmap_alloc(nbits, flags | __GFP_ZERO);
}

void
bitmap_free(const unsigned long *bitmap)
{
	kfree(bitmap);
}

static DEFINE_SPINLOCK(lkpi_pages_lock);
static LIST_HEAD(lkpi_page_ranges);
#define LKPI_PFN_HASH_BITS 12
static struct hlist_head lkpi_pfn_hash[1 << LKPI_PFN_HASH_BITS];

static struct hlist_head *
pfn_bucket(unsigned long pfn)
{
	return &lkpi_pfn_hash[hash_long(pfn, LKPI_PFN_HASH_BITS)];
}

void
lkpi_page_range_add(struct lkpi_page_range *r)
{
	spin_lock(&lkpi_pages_lock);
	list_add(&r->entry, &lkpi_page_ranges);
	for (unsigned long i = 0; i < r->npages; i++) {
		struct page *pg = &r->pages[i];
		pg->lkpi_range = r;
		hlist_add_head(&pg->lkpi_hash, pfn_bucket(page_to_pfn(pg)));
	}
	spin_unlock(&lkpi_pages_lock);
}

void
lkpi_page_range_del(struct lkpi_page_range *r)
{
	spin_lock(&lkpi_pages_lock);
	list_del(&r->entry);
	for (unsigned long i = 0; i < r->npages; i++)
		hlist_del(&r->pages[i].lkpi_hash);
	spin_unlock(&lkpi_pages_lock);
	if (r->imported && r->va) {
		gpud_gpu_memory_cpu_end(r->md);
		r->va = NULL;
	}
}

void *
lkpi_map_page(const struct page *page, bool pin)
{
	struct lkpi_page_range *r = page->lkpi_range;
	if (!r || !r->imported)
		return page->lkpi_va;
	unsigned long offset = (page - r->pages) << PAGE_SHIFT;
	void *base = NULL;
	if (pin) {
		spin_lock(&lkpi_pages_lock);
		base = r->va;
		spin_unlock(&lkpi_pages_lock);
		if (base)
			return (char *)base + offset;
	}
	if (gpud_gpu_memory_cpu_map(r->md, &base))
		return NULL;
	if (pin) {
		spin_lock(&lkpi_pages_lock);
		bool pinned = r->va != NULL;
		r->va = base;
		spin_unlock(&lkpi_pages_lock);
		if (pinned)
			gpud_gpu_memory_cpu_end(r->md);
	}
	return (char *)base + offset;
}

void
lkpi_unmap_page(const struct page *page)
{
	struct lkpi_page_range *r = page->lkpi_range;
	if (r && r->imported)
		gpud_gpu_memory_cpu_end(r->md);
}

struct page *
lkpi_virt_to_page(const void *addr)
{
	phys_addr_t pa = lkpi_darwin_kvtophys(addr);
	if (pa)
		return lkpi_pfn_to_page(pa >> PAGE_SHIFT);
	struct page *pg = NULL;
	struct lkpi_page_range *r;
	spin_lock(&lkpi_pages_lock);
	list_for_each_entry(r, &lkpi_page_ranges, entry) {

		if (r->va != NULL && (const char *)addr >= (const char *)r->va &&
		    (const char *)addr < (const char *)r->va + (r->npages << PAGE_SHIFT)) {
			pg = &r->pages[((const char *)addr - (const char *)r->va) >> PAGE_SHIFT];
			break;
		}
	}
	spin_unlock(&lkpi_pages_lock);
	if (pg == NULL)
		pr_err("virt_to_page(%p): not a page of the LinuxKPI's\n", addr);
	return pg;
}

struct page *
lkpi_pfn_to_page(unsigned long pfn)
{
	struct page *pg = NULL, *p;
	spin_lock(&lkpi_pages_lock);
	hlist_for_each_entry(p, pfn_bucket(pfn), lkpi_hash)
		if (page_to_pfn(p) == pfn) {
			pg = p;
			break;
		}
	spin_unlock(&lkpi_pages_lock);
	if (pg == NULL)
		pr_err("pfn_to_page(%#lx): not a page of the LinuxKPI's\n", pfn);
	return pg;
}

phys_addr_t
lkpi_virt_to_phys(const volatile void *x)
{
	return lkpi_darwin_kvtophys((const void *)x);
}

void *
lkpi_phys_to_virt(phys_addr_t pa)
{
	struct page *pg = lkpi_pfn_to_page(pa >> PAGE_SHIFT);
	void *base = pg ? page_address(pg) : NULL;
	return base ? (char *)base + offset_in_page(pa) : NULL;
}

struct page *
alloc_pages(gfp_t gfp, unsigned int order)
{
	unsigned long n = 1UL << order;
	struct lkpi_page_range *r = kzalloc(sizeof(*r) + n * sizeof(struct page), gfp & ~__GFP_ZERO);
	if (r == NULL)
		return NULL;
	r->va = lkpi_darwin_malloc_pages(n << PAGE_SHIFT);
	if (r->va == NULL) {
		kfree(r);
		return NULL;
	}
	r->npages = n;
	r->pages = (struct page *)(r + 1);
	for (unsigned long i = 0; i < n; i++) {
		r->pages[i].lkpi_va = (char *)r->va + (i << PAGE_SHIFT);
		r->pages[i].lkpi_pa = lkpi_darwin_kvtophys(r->pages[i].lkpi_va);
		r->pages[i].lkpi_order = i == 0 ? order : 0;
		r->pages[i].private = (unsigned long)r;
		atomic_set(&r->pages[i]._refcount, 1);
	}
	lkpi_page_range_add(r);
	return r->pages;
}

void
__free_pages(struct page *page, unsigned int order)
{
	if (page == NULL)
		return;
	struct lkpi_page_range *r = (struct lkpi_page_range *)page->private;
	if (r == NULL || r->pages != page) {
		pr_err("__free_pages(%p): not from alloc_pages\n", page);
		return;
	}
	lkpi_page_range_del(r);
	lkpi_darwin_free_pages(r->va, r->npages << PAGE_SHIFT);
	kfree(r);
}

void
put_page(struct page *page)
{
	if (atomic_dec_and_test(&page->_refcount) && page->private &&
	    ((struct lkpi_page_range *)page->private)->pages == page)
		__free_pages(page, page->lkpi_order);
}

unsigned long
__get_free_pages(gfp_t gfp, unsigned int order)
{
	struct page *p = alloc_pages(gfp, order);
	return p ? (unsigned long)p->lkpi_va : 0;
}

unsigned long
get_zeroed_page(gfp_t gfp)
{
	return __get_free_pages(gfp | __GFP_ZERO, 0);
}

void
free_pages(unsigned long addr, unsigned int order)
{
	if (addr)
		__free_pages(lkpi_virt_to_page((void *)addr), order);
}

void *
vmap(struct page **pages, unsigned int count, unsigned long flags, pgprot_t prot)
{

	if (!count || !pages || !pages[0])
		return NULL;
	struct lkpi_page_range *r = pages[0]->lkpi_range;
	if (r && r->imported) {
		if (count > r->npages - (pages[0] - r->pages))
			return NULL;
		for (unsigned int i = 1; i < count; i++)
			if (pages[i] != pages[0] + i)
				return NULL;
		return lkpi_map_page(pages[0], false);
	}
	if (!pages[0]->lkpi_va)
		return NULL;
	for (unsigned int i = 1; i < count; i++)
		if (!pages[i] || (char *)pages[i]->lkpi_va != (char *)pages[0]->lkpi_va + ((unsigned long)i << PAGE_SHIFT)) {
			pr_err("vmap of %u discontiguous pages: not supported\n", count);
			return NULL;
		}
	return pages[0]->lkpi_va;
}

void
vunmap(const void *addr)
{
	phys_addr_t pa = lkpi_darwin_kvtophys(addr);
	struct page *page = pa ? lkpi_pfn_to_page(pa >> PAGE_SHIFT) : NULL;
	if (page)
		lkpi_unmap_page(page);
}

bool
is_vmalloc_addr(const void *x)
{
	return false;
}
