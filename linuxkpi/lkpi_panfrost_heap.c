/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#include <linux/kernel.h>
#include <linux/fs.h>
#include <linux/mm.h>
#include <linux/kref.h>
#include <linux/mutex.h>
#include <linux/slab.h>
#include <linux/workqueue.h>
#include <lkpi/lkpi.h>
#include <lkpi/darwin.h>
#include <lkpi/panfrost.h>
#include "gpud_gpu_account.h"
#include "gpud_gpu_memory.h"
#define PF_HEAP_CHUNK (2U * 1024 * 1024)
struct pf_heap_chunk {
    struct list_head link;
    struct lkpi_page_range range;
    pgoff_t first;
    struct page pages[PF_HEAP_CHUNK/PAGE_SIZE];
};
struct pf_heap {
    struct list_head link, chunks;
    struct address_space *mapping;
    struct gpud_gpu_budget *budget;
    u64 size;
};
static LIST_HEAD(pf_heaps);
static DEFINE_MUTEX(pf_heap_lock);
static struct pf_heap_chunk *pf_spare;
static void heap_refill(struct work_struct *work);
static DECLARE_WORK(pf_refill, heap_refill);
static struct pf_heap_chunk *heap_chunk_alloc(struct gpud_gpu_budget *budget,int *error)
{
    struct pf_heap_chunk *c=kzalloc(sizeof(*c),GFP_KERNEL);
    if (!c) { *error=-ENOMEM; return NULL; }
    void *pixels=NULL;
    void *memory=lkpi_darwin_gpu_alloc_charged(PF_HEAP_CHUNK,gpud_gpu_dma_mask(),&pixels,budget,error);
    if (!memory) { kfree(c); return NULL; }
    c->range=(struct lkpi_page_range){.va=pixels,.npages=PF_HEAP_CHUNK/PAGE_SIZE,
        .pages=c->pages,.md=memory,.uncached=true,.pageable=true};
    for (unsigned int n=0;n<PF_HEAP_CHUNK/PAGE_SIZE;n++) {
        struct page *page=&c->pages[n];
        page->lkpi_va=(char *)pixels+(n<<PAGE_SHIFT);
        page->lkpi_pa=lkpi_darwin_md_phys(memory,(u64)n<<PAGE_SHIFT);
        atomic_set(&page->_refcount,1);
    }
    *error=0;
    return c;
}
static void heap_refill(struct work_struct *work)
{
    (void)work;
    mutex_lock(&pf_heap_lock);
    bool wanted=!pf_spare && !list_empty(&pf_heaps);
    mutex_unlock(&pf_heap_lock);
    if (!wanted) return;
    int error;
    struct pf_heap_chunk *c=heap_chunk_alloc(NULL,&error);
    if (!c) return;
    mutex_lock(&pf_heap_lock);
    if (!pf_spare && !list_empty(&pf_heaps)) { pf_spare=c; c=NULL; }
    mutex_unlock(&pf_heap_lock);
    if (c) { lkpi_darwin_dma_free(c->range.md); kfree(c); }
}
int lkpi_panfrost_heap_attach(struct address_space *mapping,struct gpud_gpu_budget *b,u64 size)
{
    struct gpud_gpu_memory_limits limits;
    if (b) gpud_gpu_account_limits(b,&limits);
    if (!mapping || !b || !size || (size&(PF_HEAP_CHUNK-1)) || size>limits.session_virtual_bytes) return -EINVAL;
    struct pf_heap *h=kzalloc(sizeof(*h),GFP_KERNEL);
    if (!h) return -ENOMEM;
    mutex_lock(&pf_heap_lock);
    struct pf_heap *other;
    list_for_each_entry(other,&pf_heaps,link) if (other->mapping==mapping) {
        mutex_unlock(&pf_heap_lock); kfree(h); return -EEXIST;
    }
    int error=lkpi_errno_from_bsd(gpud_gpu_account_reserve(b,size));
    if (!error) {
        h->mapping=mapping; h->budget=b; h->size=size;
        gpud_gpu_account_retain(b); INIT_LIST_HEAD(&h->chunks); list_add_tail(&h->link,&pf_heaps);
        if (!pf_spare) schedule_work(&pf_refill);
    }
    mutex_unlock(&pf_heap_lock);
    if (error) kfree(h);
    return error;
}
struct page *lkpi_panfrost_heap_page(struct address_space *mapping,pgoff_t index)
{
    struct page *result=ERR_PTR(-ENOENT);
    mutex_lock(&pf_heap_lock);
    struct pf_heap *h;
    list_for_each_entry(h,&pf_heaps,link) {
        if (h->mapping!=mapping) continue;
        if (index>=h->size/PAGE_SIZE) { result=ERR_PTR(-ERANGE); break; }
        pgoff_t first=index&~((pgoff_t)(PF_HEAP_CHUNK/PAGE_SIZE)-1);
        struct pf_heap_chunk *c,*found=NULL;
        list_for_each_entry(c,&h->chunks,link) if (c->first==first) { found=c; break; }
        if (!found) {
            int error;
            if (pf_spare) {
                error=lkpi_errno_from_bsd(gpud_gpu_account_charge(h->budget,pf_spare->range.md));
                if (error) { result=ERR_PTR(error); break; }
                c=pf_spare; pf_spare=NULL;
            } else {
                c=heap_chunk_alloc(h->budget,&error);
                if (!c) { result=ERR_PTR(error); break; }
            }
            c->first=first;
            for (unsigned int n=0;n<PF_HEAP_CHUNK/PAGE_SIZE;n++) {
                c->pages[n].mapping=mapping; c->pages[n].index=first+n;
            }
            lkpi_page_range_add(&c->range);
            list_add_tail(&c->link,&h->chunks); found=c;
            schedule_work(&pf_refill);
        }
        result=&found->pages[index-first]; get_page(result); break;
    }
    mutex_unlock(&pf_heap_lock);
    return result;
}
void lkpi_panfrost_heap_detach(struct address_space *mapping)
{
    struct pf_heap *h,*found=NULL;
    struct pf_heap_chunk *spare=NULL;
    mutex_lock(&pf_heap_lock);
    list_for_each_entry(h,&pf_heaps,link) if (h->mapping==mapping) { found=h; list_del(&h->link); break; }
    bool last=found && list_empty(&pf_heaps);
    mutex_unlock(&pf_heap_lock);
    if (!found) return;
    if (last) {
        cancel_work_sync(&pf_refill);
        mutex_lock(&pf_heap_lock);
        if (list_empty(&pf_heaps)) { spare=pf_spare; pf_spare=NULL; }
        mutex_unlock(&pf_heap_lock);
    }
    if (spare) { lkpi_darwin_dma_free(spare->range.md); kfree(spare); }
    while (!list_empty(&found->chunks)) {
        struct pf_heap_chunk *c=list_first_entry(&found->chunks,struct pf_heap_chunk,link);
        list_del(&c->link); lkpi_page_range_del(&c->range);
        lkpi_darwin_dma_free(c->range.md); kfree(c);
    }
    gpud_gpu_account_unreserve(found->budget,found->size);
    gpud_gpu_account_release(found->budget); kfree(found);
}
