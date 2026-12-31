/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#include <linux/interval_tree_generic.h>
#include <linux/kernel.h>
#include <linux/list.h>
#include <linux/mm.h>
#include <linux/mutex.h>
#include <linux/slab.h>
#include <lkpi/adreno_maps.h>
#include <lkpi/lkpi.h>
#include "gpud_gpu_memory.h"

struct range {
	struct rb_node node;
	struct list_head kept;
	u64 start, last, subtree;
	void *memory;
};
struct lkpi_adreno_maps {
	struct rb_root_cached ranges;
	struct list_head kept;
	u64 session;
};
#define START(range) ((range)->start)
#define LAST(range) ((range)->last)
INTERVAL_TREE_DEFINE(struct range, node, u64, subtree, START, LAST, static __maybe_unused, range_tree)
static DEFINE_MUTEX(maps_lock);

struct lkpi_adreno_maps *lkpi_adreno_maps_create(void)
{
	struct lkpi_adreno_maps *maps = kzalloc(sizeof(*maps), GFP_KERNEL);
	if (!maps)
		return NULL;
	maps->ranges = RB_ROOT_CACHED;
	INIT_LIST_HEAD(&maps->kept);
	maps->session = gpud_gpu_reach_session();
	return maps;
}
static void range_end(struct lkpi_adreno_maps *maps, struct range *range)
{
	gpud_gpu_reach_map(range->memory, maps->session, -1);
	kfree(range);
}
static void range_resize(struct lkpi_adreno_maps *maps, struct range *range, u64 start, u64 last)
{
	range_tree_remove(range, &maps->ranges);
	range->start = start;
	range->last = last;
	range_tree_insert(range, &maps->ranges);
}
int lkpi_adreno_maps_add(struct lkpi_adreno_maps *maps, u64 address, u64 length, struct page *page)
{
	void *memory = page && page->lkpi_range ? page->lkpi_range->md : NULL;
	if (!memory || !length || address + (length - 1) < address)
		return -EINVAL;
	mutex_lock(&maps_lock);
	struct range *range = address ? range_tree_iter_first(&maps->ranges, address - 1, address - 1) : NULL;
	int error = 0;
	if (range && range->memory == memory && range->last == address - 1) {
		range_resize(maps, range, range->start, address + (length - 1));
	} else if ((range = kzalloc(sizeof(*range), GFP_KERNEL))) {
		range->memory = memory;
		range->start = address;
		range->last = address + (length - 1);
		gpud_gpu_reach_map(memory, maps->session, 1);
		range_tree_insert(range, &maps->ranges);
	} else {
		error = -ENOMEM;
	}
	mutex_unlock(&maps_lock);
	return error;
}
void lkpi_adreno_maps_drop(struct lkpi_adreno_maps *maps, u64 address, u64 length)
{
	if (!length)
		return;
	u64 last = address + (length - 1);
	struct range *range;
	mutex_lock(&maps_lock);
	while ((range = range_tree_iter_first(&maps->ranges, address, last))) {
		if (range->start < address && range->last > last) {
			struct range *tail = kzalloc(sizeof(*tail), GFP_KERNEL);
			if (!tail) {
				range_tree_remove(range, &maps->ranges);
				list_add(&range->kept, &maps->kept);
				continue;
			}
			tail->memory = range->memory;
			tail->start = last + 1;
			tail->last = range->last;
			gpud_gpu_reach_map(tail->memory, maps->session, 1);
			range_tree_insert(tail, &maps->ranges);
			range_resize(maps, range, range->start, address - 1);
		} else if (range->start < address) {
			range_resize(maps, range, range->start, address - 1);
		} else if (range->last > last) {
			range_resize(maps, range, last + 1, range->last);
		} else {
			range_tree_remove(range, &maps->ranges);
			range_end(maps, range);
		}
	}
	mutex_unlock(&maps_lock);
}
void lkpi_adreno_maps_end(struct lkpi_adreno_maps *maps)
{
	if (!maps)
		return;
	struct range *range, *next;
	lkpi_adreno_maps_drop(maps, 0, U64_MAX);
	lkpi_adreno_maps_drop(maps, U64_MAX, 1);
	mutex_lock(&maps_lock);
	list_for_each_entry_safe(range, next, &maps->kept, kept)
		range_end(maps, range);
	mutex_unlock(&maps_lock);
	kfree(maps);
}
