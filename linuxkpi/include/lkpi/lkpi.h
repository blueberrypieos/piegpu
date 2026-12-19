/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */

#ifndef _LKPI_LKPI_H
#define _LKPI_LKPI_H

#include <linux/types.h>
#include <linux/list.h>

struct page;
struct task_struct;

struct lkpi_page_range {
	struct list_head entry;
	void *va;
	unsigned long npages;
	struct page *pages;
	void *md;
	bool uncached;
	bool pageable;
	bool imported;
};
void lkpi_page_range_add(struct lkpi_page_range *r);
void lkpi_page_range_del(struct lkpi_page_range *r);

struct device;
void lkpi_irq_gpu_owned(struct device *dev);
void *lkpi_gpu_bind(int (*register_driver)(void), const char *driver, int *registered, int *error);
int lkpi_errno_to_bsd(int linux_errno);
int lkpi_errno_from_bsd(int bsd_errno);

int lkpi_init(void);
void lkpi_fini(void);
int lkpi_timer_init(void);
void lkpi_timer_fini(void);
int lkpi_workqueue_init(void);
void lkpi_workqueue_fini(void);
struct task_struct *lkpi_kthread_run_realtime(int (*threadfn)(void *data), void *data, const char namefmt[], ...);
int lkpi_rcu_init(void);
void lkpi_rcu_fini(void);

void lkpi_timer_free_check(const void *addr, size_t size);

int lkpi_timer_pending_count(bool report);

bool lkpi_workqueues_quiet(bool report);

#endif
