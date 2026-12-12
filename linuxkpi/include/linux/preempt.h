/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_PREEMPT_H
#define _LKPI_LINUX_PREEMPT_H
#define preempt_disable() barrier()
#define preempt_enable() barrier()
#define preempt_enable_no_resched() barrier()
#define preempt_count() 0
#define preemptible() 1
#define in_interrupt() 0
#define in_irq() 0
#define in_hardirq() 0
#define in_softirq() 0
#define in_serving_softirq() 0
#define in_task() 1
#define in_atomic() 0
#define in_nmi() 0
#define migrate_disable() do { } while (0)
#define migrate_enable() do { } while (0)
#define PREEMPT_DISABLE_OFFSET 0
#endif
