/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#include <linux/kernel.h>
#include <linux/io-pgtable.h>
#include <linux/slab.h>
#include <linux/string.h>
#include <linux/mutex.h>
#include <linux/list.h>
#include <lkpi/darwin.h>
#include <lkpi/panfrost.h>
#include "gpud_gpu_memory.h"
#define PF_TABLE_CHUNK 16384U
#define PF_TABLE_BYTES 4096U
#define PF_TABLE_COUNT (PF_TABLE_CHUNK / PF_TABLE_BYTES)
#define PF_DIRECTORY_SIZE 8192U
#define PF_TABLE_RESERVE 2U
#define PF_CACHE_LINE 64U
struct lkpi_panfrost_pool {
    struct list_head available;
    struct gpud_gpu_budget *budget;
    unsigned int chunks;
};
struct pf_directory {
    uintptr_t key;
    struct pf_chunk *chunk;
    struct pf_directory *next, **prev;
};
struct pf_chunk {
    struct list_head link;
    struct pf_directory cpu_entry,bus_entry;
    struct lkpi_panfrost_pool *pool;
    void *memory,*cpu;
    phys_addr_t bus;
    u64 used[(PF_TABLE_COUNT + 63) / 64];
    unsigned int live;
};
static struct pf_directory *cpu_directory[PF_DIRECTORY_SIZE],*bus_directory[PF_DIRECTORY_SIZE];
static unsigned int directory_count;
static DEFINE_MUTEX(pf_table_lock);
static struct pf_chunk *table_reserve[PF_TABLE_RESERVE];
static unsigned int directory_hash(uintptr_t key) { return (key^(key>>13)^(key>>27))&(PF_DIRECTORY_SIZE-1); }
static struct pf_chunk *directory_find(struct pf_directory **directory,uintptr_t address)
{
    uintptr_t key=address>>14;
    for (struct pf_directory *e=directory[directory_hash(key)];e;e=e->next)
        if (e->key==key) return e->chunk;
    return NULL;
}
static void directory_add(struct pf_directory **directory,uintptr_t address,struct pf_chunk *chunk,struct pf_directory *entry)
{
    uintptr_t key=address>>14;
    struct pf_directory **head=&directory[directory_hash(key)];
    *entry=(struct pf_directory){key,chunk,*head,head};
    if (*head) (*head)->prev=&entry->next;
    *head=entry;
}
static void directory_remove(struct pf_directory *entry)
{
    *entry->prev=entry->next;
    if (entry->next) entry->next->prev=entry->prev;
}
struct lkpi_panfrost_pool *lkpi_panfrost_pool_create(struct gpud_gpu_budget *budget)
{
    if (!budget) return NULL;
    struct lkpi_panfrost_pool *pool=kzalloc(sizeof(*pool),GFP_KERNEL);
    if (!pool) return NULL;
    INIT_LIST_HEAD(&pool->available); pool->budget=budget; gpud_gpu_account_retain(budget);
    return pool;
}
struct lkpi_panfrost_pool *lkpi_panfrost_pool_create_shared(void)
{
    struct lkpi_panfrost_pool *pool=kzalloc(sizeof(*pool),GFP_KERNEL);
    if (pool) INIT_LIST_HEAD(&pool->available);
    return pool;
}
static struct pf_chunk *table_chunk_alloc(struct gpud_gpu_budget *budget)
{
    struct pf_chunk *chunk=kzalloc(sizeof(*chunk),GFP_KERNEL);
    if (!chunk) return NULL;
    int error;
    chunk->memory=lkpi_darwin_gpu_table_alloc(PF_TABLE_CHUNK,gpud_gpu_dma_mask(),&chunk->cpu,budget,&error);
    if (!chunk->memory) { kfree(chunk); return NULL; }
    return chunk;
}
static void table_chunk_free(struct pf_chunk *chunk) { lkpi_darwin_dma_free(chunk->memory); kfree(chunk); }
void lkpi_panfrost_table_reclaim(void)
{
    struct pf_chunk *drop[PF_TABLE_RESERVE];
    mutex_lock(&pf_table_lock);
    for (unsigned int i=0;i<PF_TABLE_RESERVE;i++) {
        drop[i]=table_reserve[i];
        table_reserve[i]=NULL;
    }
    mutex_unlock(&pf_table_lock);
    for (unsigned int i=0;i<PF_TABLE_RESERVE;i++) if (drop[i]) table_chunk_free(drop[i]);
}
void lkpi_panfrost_table_refill(u64 generation)
{
    for (unsigned int i=0;i<PF_TABLE_RESERVE;i++) {
        if (generation!=lkpi_panfrost_heap_generation()) return;
        mutex_lock(&pf_table_lock);
        struct pf_chunk *chunk=table_reserve[i];
        mutex_unlock(&pf_table_lock);
        if (chunk || !(chunk=table_chunk_alloc(NULL))) continue;
        mutex_lock(&pf_table_lock);
        if (generation==lkpi_panfrost_heap_generation() && !table_reserve[i]) { table_reserve[i]=chunk; chunk=NULL; }
        mutex_unlock(&pf_table_lock);
        if (chunk) table_chunk_free(chunk);
    }
}
static struct pf_chunk *table_reserve_take(struct gpud_gpu_budget *budget)
{
    for (unsigned int i=0;i<PF_TABLE_RESERVE;i++) {
        struct pf_chunk *chunk=table_reserve[i];
        if (!chunk) continue;
        if (gpud_gpu_account_charge(budget,chunk->memory)) return NULL;
        table_reserve[i]=NULL;
        return chunk;
    }
    return table_chunk_alloc(budget);
}
static struct pf_chunk *pool_chunk_create(struct lkpi_panfrost_pool *pool)
{
    struct pf_chunk *chunk=table_reserve_take(pool->budget);
    if (!chunk) return NULL;
    u64 bus=0;
    int valid=chunk->cpu && !((uintptr_t)chunk->cpu&16383) &&
        lkpi_darwin_dma_address(NULL,lkpi_darwin_md_phys(chunk->memory,0),&bus) &&
        !(bus&16383) && bus<=gpud_gpu_dma_mask() && PF_TABLE_CHUNK-1<=gpud_gpu_dma_mask()-bus;
    chunk->bus=bus; chunk->pool=pool;
    if (!valid || directory_count>=PF_DIRECTORY_SIZE || directory_find(cpu_directory,(uintptr_t)chunk->cpu) ||
        directory_find(bus_directory,bus)) {
        table_chunk_free(chunk); return NULL;
    }
    directory_add(cpu_directory,(uintptr_t)chunk->cpu,chunk,&chunk->cpu_entry);
    directory_add(bus_directory,bus,chunk,&chunk->bus_entry);
    directory_count++;
    pool->chunks++;
    list_add_tail(&chunk->link,&pool->available);
    return chunk;
}
void lkpi_panfrost_table_clean(const void *address,size_t size)
{
    uintptr_t line=(uintptr_t)address&~(uintptr_t)(PF_CACHE_LINE-1),end=(uintptr_t)address+size;
    __asm__ volatile("dsb ishst" ::: "memory");
    for (;line<end;line+=PF_CACHE_LINE) __asm__ volatile("dc civac, %0" :: "r"(line) : "memory");
    __asm__ volatile("dsb sy" ::: "memory");
}
void *lkpi_panfrost_pool_alloc(struct lkpi_panfrost_pool *pool,size_t size,gfp_t flags)
{
    (void)flags;
    if (!pool || !size || size>PF_TABLE_BYTES) return NULL;
    mutex_lock(&pf_table_lock);
    struct pf_chunk *found=list_empty(&pool->available)?pool_chunk_create(pool):
        list_first_entry(&pool->available,struct pf_chunk,link);
    void *result=NULL;
    if (found) for (unsigned int i=0;i<PF_TABLE_COUNT;i++) {
        u64 bit=1ULL<<(i&63);
        if (found->used[i>>6]&bit) continue;
        found->used[i>>6]|=bit;
        if (++found->live==PF_TABLE_COUNT) list_del(&found->link);
        result=(char *)found->cpu+i*PF_TABLE_BYTES;
        memset(result,0,PF_TABLE_BYTES);
        lkpi_panfrost_table_clean(result,PF_TABLE_BYTES);
        break;
    }
    mutex_unlock(&pf_table_lock); return result;
}
static void pool_chunk_free(struct pf_chunk *chunk)
{
    list_del(&chunk->link);
    directory_remove(&chunk->cpu_entry); directory_remove(&chunk->bus_entry);
    directory_count--;
    chunk->pool->chunks--;
    table_chunk_free(chunk);
}
void lkpi_panfrost_pool_free(struct lkpi_panfrost_pool *pool,void *pages,size_t size)
{
    mutex_lock(&pf_table_lock);
    struct pf_chunk *chunk=directory_find(cpu_directory,(uintptr_t)pages);
    size_t offset=chunk?(uintptr_t)pages-(uintptr_t)chunk->cpu:PF_TABLE_CHUNK;
    unsigned int index=offset/PF_TABLE_BYTES;
    if (!pool || !chunk || chunk->pool!=pool || !size || size>PF_TABLE_BYTES || offset>=PF_TABLE_CHUNK ||
        offset%PF_TABLE_BYTES || !(chunk->used[index>>6]&(1ULL<<(index&63)))) panic("Panfrost page-table pool release outside allocation");
    chunk->used[index>>6]&=~(1ULL<<(index&63));
    if (chunk->live--==PF_TABLE_COUNT) list_add_tail(&chunk->link,&pool->available);
    if (!chunk->live) pool_chunk_free(chunk);
    mutex_unlock(&pf_table_lock);
}
void lkpi_panfrost_pool_destroy(struct lkpi_panfrost_pool *pool)
{
    if (!pool) return;
    mutex_lock(&pf_table_lock);
    if (pool->chunks) panic("Panfrost page-table pool still owns tables");
    mutex_unlock(&pf_table_lock);
    gpud_gpu_account_release(pool->budget); kfree(pool);
}
phys_addr_t lkpi_panfrost_table_bus(const void *address)
{
    mutex_lock(&pf_table_lock);
    struct pf_chunk *chunk=directory_find(cpu_directory,(uintptr_t)address);
    size_t offset=chunk?(uintptr_t)address-(uintptr_t)chunk->cpu:PF_TABLE_CHUNK;
    phys_addr_t bus=offset<PF_TABLE_CHUNK?chunk->bus+offset:0;
    mutex_unlock(&pf_table_lock);
    if (!bus) panic("Panfrost page-table address outside retained backing");
    return bus;
}
void *lkpi_panfrost_table_cpu(phys_addr_t address)
{
    mutex_lock(&pf_table_lock);
    struct pf_chunk *chunk=directory_find(bus_directory,address);
    void *cpu=chunk && address>=chunk->bus && address-chunk->bus<PF_TABLE_CHUNK?(char *)chunk->cpu+(address-chunk->bus):NULL;
    mutex_unlock(&pf_table_lock);
    if (!cpu) panic("Panfrost page-table walk outside retained backing");
    return cpu;
}
extern struct io_pgtable_init_fns io_pgtable_arm_mali_lpae_init_fns;
extern struct io_pgtable_init_fns io_pgtable_arm_64_lpae_s1_init_fns;
static struct io_pgtable_init_fns *pf_table_format(enum io_pgtable_fmt fmt)
{
    if (fmt==ARM_MALI_LPAE) return &io_pgtable_arm_mali_lpae_init_fns;
    if (fmt==ARM_64_LPAE_S1) return &io_pgtable_arm_64_lpae_s1_init_fns;
    return NULL;
}
struct io_pgtable_ops *alloc_io_pgtable_ops(enum io_pgtable_fmt fmt,struct io_pgtable_cfg *cfg,void *cookie)
{
    struct io_pgtable_init_fns *f=pf_table_format(fmt);
    if (!f || !cfg->alloc || !cfg->free || cfg->oas>gpud_gpu_dma_bits() || (cfg->quirks&IO_PGTABLE_QUIRK_ARM_HD)) return NULL;
    struct io_pgtable *table=f->alloc(cfg,cookie);
    if (!table) return NULL;
    table->fmt=fmt; table->cookie=cookie; table->cfg=*cfg;
    return &table->ops;
}
void free_io_pgtable_ops(struct io_pgtable_ops *ops)
{
    if (!ops) return;
    struct io_pgtable *table=io_pgtable_ops_to_pgtable(ops);
    struct io_pgtable_init_fns *f=pf_table_format(table->fmt);
    if (!f) panic("Panfrost page-table format is not admitted");
    io_pgtable_tlb_flush_all(table);
    f->free(table);
}
