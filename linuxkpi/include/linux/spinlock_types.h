/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_SPINLOCK_TYPES_H
#define _LKPI_LINUX_SPINLOCK_TYPES_H
#include <lkpi/sleeplock.h>
#include <linux/lockdep_types.h>
typedef struct spinlock {
	struct lkpi_sleeplock l;
} spinlock_t;
typedef struct raw_spinlock {
	struct lkpi_sleeplock l;
} raw_spinlock_t;
typedef struct {
	struct lkpi_sleeplock l;
} rwlock_t;
#define __SPIN_LOCK_UNLOCKED(name) { }
#define __RAW_SPIN_LOCK_UNLOCKED(name) { }
#define __RW_LOCK_UNLOCKED(name) { }
#define DEFINE_SPINLOCK(x) spinlock_t x = __SPIN_LOCK_UNLOCKED(x)
#define DEFINE_RAW_SPINLOCK(x) raw_spinlock_t x = __RAW_SPIN_LOCK_UNLOCKED(x)
#define DEFINE_RWLOCK(x) rwlock_t x = __RW_LOCK_UNLOCKED(x)
#endif
