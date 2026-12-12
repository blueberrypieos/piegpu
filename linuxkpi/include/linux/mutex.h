/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_MUTEX_H
#define _LKPI_LINUX_MUTEX_H
#include <linux/mutex_types.h>
#include <linux/list.h>
#include <linux/lockdep.h>
#include <linux/cleanup.h>
#include <linux/atomic.h>
#include <linux/err.h>

#define __MUTEX_INITIALIZER(name) { }
#define DEFINE_MUTEX(name) struct mutex name = __MUTEX_INITIALIZER(name)
static inline void __mutex_init(struct mutex *m, const char *name, struct lock_class_key *key) { m->l.owner = 0; }
#define mutex_init(m) __mutex_init((m), #m, NULL)
#define mutex_init_with_key(m, k) mutex_init(m)
#define mutex_destroy(m) do { (void)(m); } while (0)
static inline int drmm_mutex_init_stub(void) { return 0; }
static inline void mutex_lock(struct mutex *m) { lkpi_sleeplock_lock(&m->l); }
static inline int mutex_lock_interruptible(struct mutex *m) { return lkpi_sleeplock_lock_interruptible(&m->l); }
static inline int mutex_lock_killable(struct mutex *m) { return lkpi_sleeplock_lock_killable(&m->l); }
static inline int mutex_trylock(struct mutex *m) { return lkpi_sleeplock_trylock(&m->l); }
static inline void mutex_unlock(struct mutex *m) { lkpi_sleeplock_unlock(&m->l); }
static inline bool mutex_is_locked(struct mutex *m) { return lkpi_sleeplock_locked(&m->l); }
#define mutex_lock_nested(m, s) mutex_lock(m)
#define mutex_lock_interruptible_nested(m, s) mutex_lock_interruptible(m)
#define mutex_lock_killable_nested(m, s) mutex_lock_killable(m)
#define mutex_lock_nest_lock(m, n) mutex_lock(m)
#define mutex_lock_io(m) mutex_lock(m)
int atomic_dec_and_mutex_lock(atomic_t *cnt, struct mutex *lock);
DEFINE_GUARD(mutex, struct mutex *, mutex_lock(_T), mutex_unlock(_T))
DEFINE_GUARD_COND(mutex, _try, mutex_trylock(_T))
DEFINE_GUARD_COND(mutex, _intr, mutex_lock_interruptible(_T), _RET == 0)
#endif
