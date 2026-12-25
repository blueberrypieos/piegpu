/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#include <linux/dma-buf.h>
#include <linux/fs.h>
#include <linux/iosys-map.h>
#include <linux/mm.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/scatterlist.h>
#include <linux/slab.h>
#include <linux/workqueue.h>
#include <lkpi/darwin.h>
#include <lkpi/lkpi.h>
#include "gpud.h"
#include "gpud_gpu_memory.h"
#include "gpud_gpu_address.h"
#include <lkpi/panfrost.h>
struct gpu_surface {
    struct gpu_surface *next, **prev;
    struct work_struct release;
    struct dma_buf *buffer;
    struct gpud_gpu_memory memory;
    struct lkpi_page_range range;
    bool display_pool;
    struct page pages[];
};
struct surface_index {
    struct gpu_surface **buckets;
    unsigned int capacity, count;
};
static struct surface_index surface_cache;
static DEFINE_SPINLOCK(surface_lock);
static DEFINE_MUTEX(import_lock);
static struct workqueue_struct *release_queue;
static struct { unsigned long long at; unsigned int waiting, tries; bool left; } display_images;

static bool surface_in_display_pool(const struct gpud_gpu_memory *memory)
{
    int length=0;
    const void *value=of_get_property(of_find_node_by_path("/chosen"),"pieboot,display-pool",&length);
    u64 range[2];
    if (!value || length!=sizeof(range) || !memory->count) return false;
    memcpy(range,value,sizeof(range));
    if (range[0]>U64_MAX-range[1]) return false;
    for (unsigned int i=0;i<memory->count;i++) {
        const struct gpud_gpu_segment *segment=&memory->segments[i];
        if (segment->bus<range[0] || segment->length>range[1] || segment->bus-range[0]>range[1]-segment->length) return false;
    }
    return true;
}
static unsigned int surface_bucket(unsigned int identity)
{
    unsigned int hash=identity*2654435769U;
    return (hash^(hash>>16))&(surface_cache.capacity-1);
}
static void surface_insert(struct gpu_surface *surface)
{
    struct gpu_surface **head=&surface_cache.buckets[surface_bucket(surface->memory.identity)];
    surface->prev=head;
    surface->next=*head;
    if (*head) (*head)->prev=&surface->next;
    *head=surface;
    surface_cache.count++;
}
static void surface_remove(struct gpu_surface *surface)
{
    *surface->prev=surface->next;
    if (surface->next) surface->next->prev=surface->prev;
    surface_cache.count--;
}
static int surface_reserve(void)
{
    spin_lock(&surface_lock);
    unsigned int size=surface_cache.capacity;
    int full=surface_cache.count==size;
    spin_unlock(&surface_lock);
    if (!full) return 0;
    if (size>UINT_MAX/2) return -ENOMEM;
    unsigned int capacity=size?size*2:64;
    struct gpu_surface **buckets=kcalloc(capacity,sizeof(*buckets),GFP_KERNEL);
    if (!buckets) return -ENOMEM;
    spin_lock(&surface_lock);
    struct gpu_surface **old=surface_cache.buckets;
    surface_cache=(struct surface_index){.buckets=buckets,.capacity=capacity};
    for (unsigned int i=0;i<size;i++) {
        for (struct gpu_surface *surface=old[i],*next;surface;surface=next) {
            next=surface->next;
            surface_insert(surface);
        }
    }
    spin_unlock(&surface_lock);
    kfree(old);
    return 0;
}
static void surface_cache_fini(void)
{
    spin_lock(&surface_lock);
    unsigned int count=surface_cache.count;
    struct gpu_surface **buckets=surface_cache.buckets;
    surface_cache=(struct surface_index){0};
    spin_unlock(&surface_lock);
    if (count) panic("GPU release queue teardown cached_surfaces=%u expected=0",count);
    kfree(buckets);
}
int gpud_gpu_surface_init(void)
{
    if (release_queue) return 0;
    release_queue=alloc_ordered_workqueue("gpud-gpu-release",0);
    return release_queue?0:-ENOMEM;
}
void gpud_gpu_surface_flush(void)
{
    if (release_queue) flush_workqueue(release_queue);
}
void gpud_gpu_surface_fini(void)
{
    if (!release_queue) return;
    gpud_gpu_surface_flush();
    surface_cache_fini();
    destroy_workqueue(release_queue);
    release_queue=NULL;
}
static struct sg_table *surface_map(struct dma_buf_attachment *attach, enum dma_data_direction direction)
{
    (void)direction;
    struct gpu_surface *surface = attach->dmabuf->priv;
    struct sg_table *table = kzalloc(sizeof(*table), GFP_KERNEL);
    if (!table) return ERR_PTR(-ENOMEM);
    int error = sg_alloc_table(table, surface->memory.count, GFP_KERNEL);
    if (error) { kfree(table); return ERR_PTR(error); }
    u64 offset = 0;
    struct scatterlist *sg = table->sgl;
    for (unsigned int i = 0; i < surface->memory.count; i++, sg = sg_next(sg)) {
        const struct gpud_gpu_segment *segment = &surface->memory.segments[i];
        if (segment->length > UINT_MAX || offset >> PAGE_SHIFT >= surface->range.npages) {
            sg_free_table(table); kfree(table); return ERR_PTR(-EINVAL);
        }
        sg_set_page(sg, &surface->pages[offset >> PAGE_SHIFT], segment->length, offset & (PAGE_SIZE - 1));
        sg_dma_address(sg) = segment->bus;
        sg_dma_len(sg) = segment->length;
        offset += segment->length;
    }
    return table;
}
static void surface_unmap(struct dma_buf_attachment *attach, struct sg_table *table, enum dma_data_direction direction)
{
    (void)attach; (void)direction;
    sg_free_table(table); kfree(table);
}
static int surface_vmap(struct dma_buf *buffer, struct iosys_map *map)
{
    struct gpu_surface *surface = buffer->priv;
    void *pixels=NULL;
    int error=lkpi_errno_from_bsd(gpud_gpu_memory_cpu_map(surface->memory.handle,&pixels));
    if (error) return error;
    iosys_map_set_vaddr(map, pixels);
    return 0;
}
static void surface_vunmap(struct dma_buf *buffer, struct iosys_map *map)
{
    struct gpu_surface *surface=buffer->priv;
    (void)map;
    gpud_gpu_memory_cpu_end(surface->memory.handle);
}
static void display_image_retired(void *context)
{
    (void)context;
    spin_lock(&surface_lock);
    display_images.waiting--;
    spin_unlock(&surface_lock);
}
static void display_image_released(void *handle)
{
    unsigned long long at=lkpi_darwin_uptime_ns()+GPUD_V3D_COLLECT_IDLE_NS;
    spin_lock(&surface_lock);
    if (!display_images.waiting++ || at<display_images.at) display_images.at=at;
    display_images.tries=0;
    spin_unlock(&surface_lock);
    if (gpud_gpu_memory_on_retire(handle,display_image_retired,NULL)) display_image_retired(NULL);
}
static void surface_release_work(struct work_struct *work)
{
    struct gpu_surface *surface = container_of(work, struct gpu_surface, release);
    lkpi_page_range_del(&surface->range);
    if (surface->display_pool) display_image_released(surface->memory.handle);
    gpud_platform_memory_free(surface->memory.handle);
    kfree(surface);
}
unsigned long long gpud_gpu_surface_display_at(void)
{
    spin_lock(&surface_lock);
    unsigned long long at=display_images.waiting?display_images.at:~0ULL;
    spin_unlock(&surface_lock);
    return at;
}
unsigned int gpud_gpu_surface_display_due(void)
{
    if (lkpi_darwin_uptime_ns()<gpud_gpu_surface_display_at()) return 0;
    spin_lock(&surface_lock);
    unsigned int batches=display_images.left?GPUD_V3D_COLLECT_BATCHES:1;
    spin_unlock(&surface_lock);
    return batches;
}
void gpud_gpu_surface_display_tried(void)
{
    spin_lock(&surface_lock);
    display_images.at=lkpi_darwin_uptime_ns()+(GPUD_V3D_COLLECT_IDLE_NS<<display_images.tries);
    if (display_images.tries<GPUD_V3D_COLLECT_DOUBLINGS) display_images.tries++;
    display_images.left=display_images.waiting;
    spin_unlock(&surface_lock);
}
static void surface_release(struct dma_buf *buffer)
{
    struct gpu_surface *surface = buffer->priv;
    spin_lock(&surface_lock);
    surface_remove(surface);
    spin_unlock(&surface_lock);
    if (!release_queue) panic("GPU surface release queue=%p expected non-NULL",release_queue);
    queue_work(release_queue, &surface->release);
}
static const struct dma_buf_ops surface_operations = {
    .map_dma_buf = surface_map, .unmap_dma_buf = surface_unmap,
    .vmap = surface_vmap, .vunmap = surface_vunmap, .release = surface_release,
};
int gpud_gpu_surface_charge(void *opaque,void *budget,unsigned long long bytes)
{
    struct dma_buf *buffer=opaque;
    if (!buffer || buffer->ops!=&surface_operations) return -EINVAL;
    struct gpu_surface *surface=buffer->priv;
    if (bytes!=surface->memory.length) return -EINVAL;
    return lkpi_errno_from_bsd(gpud_gpu_account_charge(budget,surface->memory.handle));
}
int gpud_gpu_surface_range(void *opaque,unsigned long long *address,unsigned long long *length)
{
    struct dma_buf *buffer=opaque;
    *address=0; *length=0;
    if (!buffer || buffer->ops!=&surface_operations || !buffer->priv) return -EINVAL;
    struct gpu_surface *surface=buffer->priv;
    *address=surface->memory.address; *length=surface->memory.length;
    return 0;
}
static int
surface_reachable(const struct gpud_gpu_memory *memory)
{
    unsigned long long mask=gpud_gpu_dma_mask();
    for (unsigned int i=0;i<memory->count;i++) {
        const struct gpud_gpu_segment *segment=&memory->segments[i];
        if (!gpud_gpu_address_fits(segment->bus,segment->length,mask)) {
            pr_err("GPU cached import rejected segment=%u bus=%#llx bytes=%llu mask=%#llx result=%d expected=0\n",
                i,segment->bus,segment->length,mask,-ERANGE);
            return -ERANGE;
        }
    }
    return 0;
}

void *gpud_gpu_surface_export(unsigned int port, unsigned int identity)
{
    if (!identity) return ERR_PTR(-EINVAL);
    mutex_lock(&import_lock);
    spin_lock(&surface_lock);
    struct gpu_surface *surface=surface_cache.capacity?surface_cache.buckets[surface_bucket(identity)]:NULL;
    for (;surface;surface=surface->next) {
        if (surface->memory.identity == identity && file_ref_get(&surface->buffer->file->f_ref)) {
            struct dma_buf *buffer = surface->buffer;
            spin_unlock(&surface_lock);
            mutex_unlock(&import_lock);
            int error=surface_reachable(&surface->memory);
            if (error) { dma_buf_put(buffer); return ERR_PTR(error); }
            return buffer;
        }
    }
    spin_unlock(&surface_lock);
    int error=surface_reserve();
    if (error) { mutex_unlock(&import_lock); return ERR_PTR(error); }
    struct gpud_gpu_memory memory;
    error=lkpi_errno_from_bsd(gpud_gpu_memory_import_dma(port,&memory));
    if (error) { mutex_unlock(&import_lock); return ERR_PTR(error); }
    if (memory.identity!=identity || !memory.length || (memory.length&(PAGE_SIZE-1))) {
        mutex_unlock(&import_lock);
        gpud_platform_memory_free(memory.handle);
        return ERR_PTR(-EINVAL);
    }
    unsigned long pages = memory.length >> PAGE_SHIFT;
    surface = kzalloc(struct_size(surface, pages, pages), GFP_KERNEL);
    if (!surface) { mutex_unlock(&import_lock); gpud_platform_memory_free(memory.handle); return ERR_PTR(-ENOMEM); }
    surface->memory = memory;
    surface->display_pool = surface_in_display_pool(&memory);
    surface->range = (struct lkpi_page_range){ .imported = true, .npages = pages,
        .pages = surface->pages, .md = memory.handle, .uncached = true };
    for (unsigned long i = 0; i < pages; i++) {
        surface->pages[i].lkpi_pa = memory.address + i * PAGE_SIZE;
        atomic_set(&surface->pages[i]._refcount, 1);
    }
    lkpi_page_range_add(&surface->range);
    INIT_WORK(&surface->release, surface_release_work);
    DEFINE_DMA_BUF_EXPORT_INFO(info);
    info.ops = &surface_operations; info.size = memory.length; info.flags = O_RDWR; info.priv = surface;
    struct dma_buf *buffer = dma_buf_export(&info);
    if (IS_ERR(buffer)) {
        lkpi_page_range_del(&surface->range); gpud_platform_memory_free(memory.handle); kfree(surface);
        mutex_unlock(&import_lock); return buffer;
    }
    surface->buffer = buffer;
    spin_lock(&surface_lock);
    surface_insert(surface);
    spin_unlock(&surface_lock);
    mutex_unlock(&import_lock);
    return buffer;
}
