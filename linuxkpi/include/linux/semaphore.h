/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_SEMAPHORE_H
#define _LKPI_LINUX_SEMAPHORE_H
#include <linux/spinlock.h>
#include <linux/list.h>
#include <linux/wait.h>
struct semaphore {
	spinlock_t lock;
	unsigned int count;
	wait_queue_head_t wait;
};
#define __SEMAPHORE_INITIALIZER(name, n) { .count = n, .wait = __WAIT_QUEUE_HEAD_INITIALIZER((name).wait) }
#define DEFINE_SEMAPHORE(_name, _n) struct semaphore _name = __SEMAPHORE_INITIALIZER(_name, _n)
void sema_init(struct semaphore *sem, int val);
void down(struct semaphore *sem);
int down_interruptible(struct semaphore *sem);
int down_trylock(struct semaphore *sem);
int down_timeout(struct semaphore *sem, long jiffies);
void up(struct semaphore *sem);
#endif
