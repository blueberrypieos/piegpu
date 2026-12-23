/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#include <linux/kernel.h>
#include <linux/fs.h>
#include <linux/mm.h>
#include <linux/kref.h>
#include <linux/mutex.h>
#include <linux/slab.h>
#include <linux/wait.h>
#include <linux/workqueue.h>
#include <lkpi/lkpi.h>
#include <lkpi/darwin.h>
#include <lkpi/panfrost.h>
#include "gpud_gpu_account.h"
#include "gpud_gpu_memory.h"
#define PF_HEAP_CHUNK (2U * 1024 * 1024)
#define PF_RESERVE_IDLE 2U
#define PF_RESERVE_BUSY 4U
#define PF_RESERVE_BUSY_MS 2000U
#define PF_FILL_WAIT_MS 20000U
struct pf_heap_chunk {
    struct list_head link;
    struct lkpi_page_range range;
    pgoff_t first;
    struct page pages[PF_HEAP_CHUNK/PAGE_SIZE];
};
struct pf_heap {
    struct list_head chunks;
    struct gpud_gpu_budget *budget;
    u64 size;
};
static unsigned int pf_heaps;
static DEFINE_MUTEX(pf_heap_lock);
static LIST_HEAD(pf_reserve);
static unsigned int pf_reserved,pf_reserve_target=PF_RESERVE_IDLE;
static u64 pf_generation;
static enum { PF_FILL_NONE, PF_FILL_RESERVE, PF_FILL_FAULT } pf_filling;
static DECLARE_WAIT_QUEUE_HEAD(pf_filled);
static void heap_refill(struct work_struct *work);
static void heap_quiet(struct work_struct *work);
static DECLARE_WORK(pf_refill, heap_refill);
static DECLARE_DELAYED_WORK(pf_quiet, heap_quiet);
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
static void heap_chunk_free(struct pf_heap_chunk *c) { lkpi_darwin_dma_free(c->range.md); kfree(c); }
u64 lkpi_panfrost_heap_generation(void) { return READ_ONCE(pf_generation); }
static void heap_fill_end(void) { pf_filling=PF_FILL_NONE; wake_up_all(&pf_filled); }
static struct pf_heap_chunk *heap_reserve_take(void)
{
    struct pf_heap_chunk *c=list_first_entry(&pf_reserve,struct pf_heap_chunk,link);
    list_del(&c->link); pf_reserved--;
    return c;
}
static void heap_reserve_trim(unsigned int keep)
{
    struct pf_heap_chunk *drop[PF_RESERVE_BUSY];
    unsigned int count=0;
    mutex_lock(&pf_heap_lock);
    if (!keep) {
        WRITE_ONCE(pf_generation,pf_generation+1);
        if (pf_filling==PF_FILL_RESERVE) heap_fill_end();
    }
    if (pf_reserve_target>keep) pf_reserve_target=keep;
    while (pf_reserved>(pf_heaps?keep:0)) drop[count++]=heap_reserve_take();
    mutex_unlock(&pf_heap_lock);
    while (count) heap_chunk_free(drop[--count]);
}
static void heap_refill(struct work_struct *work)
{
    (void)work;
    mutex_lock(&pf_heap_lock);
    u64 generation=pf_generation;
    bool wanted=pf_heaps && pf_reserve_target && !pf_filling;
    mutex_unlock(&pf_heap_lock);
    if (!wanted) return;
    lkpi_panfrost_table_refill(generation);
    for (;;) {
        mutex_lock(&pf_heap_lock);
        if (generation!=pf_generation || !pf_heaps || pf_filling || pf_reserved>=pf_reserve_target) {
            mutex_unlock(&pf_heap_lock);
            return;
        }
        pf_filling=PF_FILL_RESERVE;
        mutex_unlock(&pf_heap_lock);
        int error;
        struct pf_heap_chunk *c=heap_chunk_alloc(NULL,&error);
        mutex_lock(&pf_heap_lock);
        bool keep=c && generation==pf_generation && pf_heaps && pf_reserved<pf_reserve_target;
        if (keep) { list_add_tail(&c->link,&pf_reserve); pf_reserved++; }
        if (generation==pf_generation) heap_fill_end();
        mutex_unlock(&pf_heap_lock);
        if (!keep) { if (c) heap_chunk_free(c); return; }
    }
}
static void heap_quiet(struct work_struct *work)
{
    (void)work;
    heap_reserve_trim(PF_RESERVE_IDLE);
}
void lkpi_panfrost_heap_refill(void)
{
    mutex_lock(&pf_heap_lock);
    bool wanted=pf_heaps!=0;
    if (wanted) pf_reserve_target=PF_RESERVE_BUSY;
    mutex_unlock(&pf_heap_lock);
    if (!wanted) return;
    schedule_work(&pf_refill);
    mod_delayed_work(system_wq,&pf_quiet,msecs_to_jiffies(PF_RESERVE_BUSY_MS));
}
void lkpi_panfrost_heap_reclaim(void)
{
    heap_reserve_trim(0);
    lkpi_panfrost_table_reclaim();
}
int lkpi_panfrost_heap_attach(struct address_space *mapping,struct gpud_gpu_budget *b,u64 size)
{
    struct gpud_gpu_memory_limits limits;
    if (b) gpud_gpu_account_limits(b,&limits);
    if (!mapping || !b || !size || (size&(PF_HEAP_CHUNK-1)) || size>limits.session_virtual_bytes) return -EINVAL;
    struct pf_heap *h=kzalloc(sizeof(*h),GFP_KERNEL);
    if (!h) return -ENOMEM;
    mutex_lock(&pf_heap_lock);
    if (mapping->lkpi_heap) {
        mutex_unlock(&pf_heap_lock); kfree(h); return -EEXIST;
    }
    int error=lkpi_errno_from_bsd(gpud_gpu_account_reserve(b,size));
    if (!error) {
        mapping->lkpi_heap=h; h->budget=b; h->size=size;
        gpud_gpu_account_retain(b); INIT_LIST_HEAD(&h->chunks); pf_heaps++;
        if (!pf_reserve_target) pf_reserve_target=PF_RESERVE_IDLE;
        schedule_work(&pf_refill);
    }
    mutex_unlock(&pf_heap_lock);
    if (error) kfree(h);
    return error;
}
static struct pf_heap_chunk *heap_chunk_get(struct pf_heap *h,int *error)
{
    unsigned long deadline=jiffies+msecs_to_jiffies(PF_FILL_WAIT_MS);
    while (!pf_reserved && pf_filling) {
        long left=(long)(deadline-jiffies);
        if (left<=0) { *error=-ETIMEDOUT; return NULL; }
        mutex_unlock(&pf_heap_lock);
        wait_event_timeout(pf_filled,READ_ONCE(pf_reserved) || !READ_ONCE(pf_filling),left);
        mutex_lock(&pf_heap_lock);
    }
    if (pf_reserved) {
        struct pf_heap_chunk *c=list_first_entry(&pf_reserve,struct pf_heap_chunk,link);
        *error=lkpi_errno_from_bsd(gpud_gpu_account_charge(h->budget,c->range.md));
        return *error?NULL:heap_reserve_take();
    }
    pf_filling=PF_FILL_FAULT;
    mutex_unlock(&pf_heap_lock);
    struct pf_heap_chunk *c=heap_chunk_alloc(h->budget,error);
    mutex_lock(&pf_heap_lock);
    heap_fill_end();
    return c;
}
struct page *lkpi_panfrost_heap_page(struct address_space *mapping,pgoff_t index)
{
    struct page *result=ERR_PTR(-ENOENT);
    mutex_lock(&pf_heap_lock);
    struct pf_heap *h=mapping?mapping->lkpi_heap:NULL;
    if (h) {
        if (index>=h->size/PAGE_SIZE) { result=ERR_PTR(-ERANGE); goto out; }
        pgoff_t first=index&~((pgoff_t)(PF_HEAP_CHUNK/PAGE_SIZE)-1);
        struct pf_heap_chunk *c,*found=NULL;
        list_for_each_entry(c,&h->chunks,link) if (c->first==first) { found=c; break; }
        if (!found) {
            int error;
            c=heap_chunk_get(h,&error);
            if (!c) { result=ERR_PTR(error); goto out; }
            c->first=first;
            for (unsigned int n=0;n<PF_HEAP_CHUNK/PAGE_SIZE;n++) {
                c->pages[n].mapping=mapping; c->pages[n].index=first+n;
            }
            lkpi_page_range_add(&c->range);
            list_add_tail(&c->link,&h->chunks); found=c;
        }
        result=&found->pages[index-first]; get_page(result);
    }
out:
    mutex_unlock(&pf_heap_lock);
    return result;
}
void lkpi_panfrost_heap_detach(struct address_space *mapping)
{
    mutex_lock(&pf_heap_lock);
    struct pf_heap *found=mapping?mapping->lkpi_heap:NULL;
    if (found) { mapping->lkpi_heap=NULL; pf_heaps--; }
    bool last=found && !pf_heaps;
    mutex_unlock(&pf_heap_lock);
    if (!found) return;
    if (last) {
        cancel_delayed_work_sync(&pf_quiet);
        cancel_work_sync(&pf_refill);
        heap_reserve_trim(PF_RESERVE_IDLE);
        lkpi_panfrost_table_reclaim();
        mutex_lock(&pf_heap_lock);
        if (!pf_heaps) pf_reserve_target=PF_RESERVE_IDLE;
        else if (pf_reserve_target) schedule_work(&pf_refill);
        mutex_unlock(&pf_heap_lock);
    }
    while (!list_empty(&found->chunks)) {
        struct pf_heap_chunk *c=list_first_entry(&found->chunks,struct pf_heap_chunk,link);
        list_del(&c->link); lkpi_page_range_del(&c->range); heap_chunk_free(c);
    }
    gpud_gpu_account_unreserve(found->budget,found->size);
    gpud_gpu_account_release(found->budget); kfree(found);
}
