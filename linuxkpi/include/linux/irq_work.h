/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_IRQ_WORK_H
#define _LKPI_LINUX_IRQ_WORK_H
#include <linux/workqueue.h>

struct irq_work {
	struct work_struct work;
	void (*func)(struct irq_work *);
};
void lkpi_irq_work_fn(struct work_struct *w);
#define IRQ_WORK_INIT(_func) { .work = { .func = lkpi_irq_work_fn }, .func = (_func) }
#define IRQ_WORK_INIT_HARD(_func) IRQ_WORK_INIT(_func)
#define DEFINE_IRQ_WORK(name, _f) struct irq_work name = IRQ_WORK_INIT(_f)
static inline void init_irq_work(struct irq_work *work, void (*func)(struct irq_work *))
{ INIT_WORK(&work->work, lkpi_irq_work_fn); work->func = func; }
bool irq_work_queue(struct irq_work *work);
void irq_work_sync(struct irq_work *work);
static inline bool irq_work_is_busy(struct irq_work *work) { return work_pending(&work->work); }
#endif
