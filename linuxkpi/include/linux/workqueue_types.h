/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_WORKQUEUE_TYPES_H
#define _LKPI_LINUX_WORKQUEUE_TYPES_H
#include <linux/types.h>
#include <linux/atomic.h>
struct work_struct;
typedef void (*work_func_t)(struct work_struct *work);
struct work_struct {
	atomic_long_t data;
	struct list_head entry;
	work_func_t func;
	struct workqueue_struct *wq;
};
#endif
