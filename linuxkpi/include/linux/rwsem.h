/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_RWSEM_H
#define _LKPI_LINUX_RWSEM_H
#include <linux/spinlock.h>
#include <linux/cleanup.h>

struct rw_semaphore {
	long count;
	int waiters;
};
#define __RWSEM_INITIALIZER(name) { 0, 0 }
#define DECLARE_RWSEM(name) struct rw_semaphore name = __RWSEM_INITIALIZER(name)
#define init_rwsem(s) do { (s)->count = 0; (s)->waiters = 0; } while (0)
void down_read(struct rw_semaphore *sem);
int down_read_interruptible(struct rw_semaphore *sem);
int down_read_killable(struct rw_semaphore *sem);
int down_read_trylock(struct rw_semaphore *sem);
void up_read(struct rw_semaphore *sem);
void down_write(struct rw_semaphore *sem);
int down_write_killable(struct rw_semaphore *sem);
int down_write_trylock(struct rw_semaphore *sem);
void up_write(struct rw_semaphore *sem);
void downgrade_write(struct rw_semaphore *sem);
#define down_read_nested(s, n) down_read(s)
#define down_write_nested(s, n) down_write(s)
#define rwsem_is_locked(s) (READ_ONCE((s)->count) != 0)
#define rwsem_assert_held(s) do { } while (0)
#define rwsem_assert_held_write(s) do { } while (0)
DEFINE_GUARD(rwsem_read, struct rw_semaphore *, down_read(_T), up_read(_T))
DEFINE_GUARD(rwsem_write, struct rw_semaphore *, down_write(_T), up_write(_T))
#endif
