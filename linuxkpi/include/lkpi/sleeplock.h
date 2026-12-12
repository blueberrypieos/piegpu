/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LKPI_SLEEPLOCK_H
#define _LKPI_LKPI_SLEEPLOCK_H

#include <linux/types.h>
#include <linux/compiler.h>

struct lkpi_sleeplock {
	unsigned long owner;
};
#define LKPI_SLEEPLOCK_WAITERS 1UL

void lkpi_sleeplock_lock(struct lkpi_sleeplock *l);

int lkpi_sleeplock_lock_interruptible(struct lkpi_sleeplock *l);

int lkpi_sleeplock_lock_killable(struct lkpi_sleeplock *l);

int lkpi_sleeplock_lock_check(struct lkpi_sleeplock *l, int mode,
    int (*check)(void *arg), void *arg);
bool lkpi_sleeplock_trylock(struct lkpi_sleeplock *l);
void lkpi_sleeplock_unlock(struct lkpi_sleeplock *l);
bool lkpi_sleeplock_owned(const struct lkpi_sleeplock *l);
static inline bool lkpi_sleeplock_locked(const struct lkpi_sleeplock *l)
{ return (__atomic_load_n(&l->owner, __ATOMIC_RELAXED) & ~LKPI_SLEEPLOCK_WAITERS) != 0; }
#endif
