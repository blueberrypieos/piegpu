/*
 * SPDX-License-Identifier: BSD-2-Clause
 * Copyright (c) 2026 The Blueberry Pie OS Authors
 */

#include <linux/kernel.h>
#include <linux/rcupdate.h>
#include <linux/slab.h>
#include <linux/spinlock.h>
#include <linux/kthread.h>
#include <linux/delay.h>
#include <linux/wait.h>
#include <lkpi/lkpi.h>

static atomic_long_t lkpi_rcu_readers = ATOMIC_LONG_INIT(0);
static DEFINE_SPINLOCK(lkpi_rcu_lock);
static struct rcu_head *lkpi_rcu_list, **lkpi_rcu_tail = &lkpi_rcu_list;
static unsigned long lkpi_rcu_queued, lkpi_rcu_done;
static DECLARE_WAIT_QUEUE_HEAD(lkpi_rcu_wq);
static DECLARE_WAIT_QUEUE_HEAD(lkpi_rcu_done_wq);
static struct task_struct *lkpi_rcu_task;

void
lkpi_rcu_read_lock(void)
{
	atomic_long_inc(&lkpi_rcu_readers);
	smp_mb();
}

void
lkpi_rcu_read_unlock(void)
{
	smp_mb();
	atomic_long_dec(&lkpi_rcu_readers);
}

void
synchronize_rcu(void)
{
	smp_mb();
	while (atomic_long_read(&lkpi_rcu_readers) != 0)
		usleep_range(100, 200);
	smp_mb();
}

void
call_rcu(struct rcu_head *head, rcu_callback_t func)
{
	head->func = func;
	head->next = NULL;
	spin_lock(&lkpi_rcu_lock);
	*lkpi_rcu_tail = head;
	lkpi_rcu_tail = &head->next;
	lkpi_rcu_queued++;
	spin_unlock(&lkpi_rcu_lock);
	wake_up(&lkpi_rcu_wq);
}

void
kvfree_call_rcu(struct rcu_head *head, void *ptr)
{
	if (head == NULL) {
		synchronize_rcu();
		kvfree(ptr);
		return;
	}
	call_rcu(head, (rcu_callback_t)(unsigned long)((char *)head - (char *)ptr));
}

static int
lkpi_rcu_thread(void *arg)
{
	while (!kthread_should_stop()) {
		wait_event_interruptible(lkpi_rcu_wq, READ_ONCE(lkpi_rcu_list) != NULL || kthread_should_stop());
		spin_lock(&lkpi_rcu_lock);
		struct rcu_head *list = lkpi_rcu_list;
		unsigned long n = lkpi_rcu_queued;
		lkpi_rcu_list = NULL;
		lkpi_rcu_tail = &lkpi_rcu_list;
		spin_unlock(&lkpi_rcu_lock);
		if (list == NULL)
			continue;
		synchronize_rcu();
		while (list) {
			struct rcu_head *next = list->next;
			unsigned long off = (unsigned long)list->func;
			if (__kvfree_rcu_offset_ok(off))
				kfree((char *)list - off);
			else
				list->func(list);
			list = next;
		}
		WRITE_ONCE(lkpi_rcu_done, n);
		wake_up_all(&lkpi_rcu_done_wq);
	}
	return 0;
}

void
rcu_barrier(void)
{
	spin_lock(&lkpi_rcu_lock);
	unsigned long n = lkpi_rcu_queued;
	spin_unlock(&lkpi_rcu_lock);
	wait_event(lkpi_rcu_done_wq, (long)(READ_ONCE(lkpi_rcu_done) - n) >= 0);
}

int
lkpi_rcu_init(void)
{
	lkpi_rcu_task = kthread_run(lkpi_rcu_thread, NULL, "lkpi-rcu");
	return IS_ERR(lkpi_rcu_task) ? PTR_ERR(lkpi_rcu_task) : 0;
}

void
lkpi_rcu_fini(void)
{
	rcu_barrier();
	kthread_stop(lkpi_rcu_task);
}
