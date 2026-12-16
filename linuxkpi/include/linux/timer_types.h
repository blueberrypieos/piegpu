/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_TIMER_TYPES_H
#define _LKPI_LINUX_TIMER_TYPES_H
#include <linux/types.h>
#include <linux/rbtree_types.h>
#include <linux/lockdep_types.h>

struct timer_list {
	struct list_head entry;
	unsigned long expires;
	u64 deadline_ns;
	void (*function)(struct timer_list *);
	u32 flags;
	struct rb_node address_node;
};
struct hrtimer;
#endif
