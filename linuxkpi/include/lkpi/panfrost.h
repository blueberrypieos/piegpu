/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef LKPI_PANFROST_H
#define LKPI_PANFROST_H
#include <linux/types.h>
#include "gpud_gpu_account.h"
#include <linux/gfp.h>
#include <linux/mm_types_task.h>
struct gpud_gpu_budget;
struct lkpi_panfrost_pool;
struct lkpi_panfrost_pool *lkpi_panfrost_pool_create(struct gpud_gpu_budget *);
struct lkpi_panfrost_pool *lkpi_panfrost_pool_create_shared(void);
void lkpi_panfrost_pool_destroy(struct lkpi_panfrost_pool *);
void *lkpi_panfrost_pool_alloc(struct lkpi_panfrost_pool *,size_t,gfp_t);
void lkpi_panfrost_pool_free(struct lkpi_panfrost_pool *,void *,size_t);
phys_addr_t lkpi_panfrost_table_bus(const void *address);
void *lkpi_panfrost_table_cpu(phys_addr_t address);
void lkpi_panfrost_table_clean(const void *address, size_t size);
u64 lkpi_panfrost_heap_generation(void);
void lkpi_panfrost_table_refill(u64 generation);
void lkpi_panfrost_table_reclaim(void);
struct address_space;
struct page;
struct gpud_gpu_budget;
int lkpi_panfrost_heap_attach(struct address_space *mapping, struct gpud_gpu_budget *budget, u64 size);
void lkpi_panfrost_heap_detach(struct address_space *mapping);
struct page *lkpi_panfrost_heap_page(struct address_space *mapping, pgoff_t index);
void lkpi_panfrost_heap_refill(void);
void lkpi_panfrost_heap_reclaim(void);
#endif
