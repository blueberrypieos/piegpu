/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_SPINLOCK_H
#define _LKPI_LINUX_SPINLOCK_H
#include <linux/spinlock_types.h>
#include <linux/lockdep.h>
#include <linux/cleanup.h>
#include <linux/irqflags.h>
#include <linux/preempt.h>
#include <linux/bottom_half.h>
#include <linux/atomic.h>
#include <linux/compiler.h>

#define spin_lock_init(s) do { (s)->l.owner = 0; } while (0)
#define raw_spin_lock_init(s) spin_lock_init(s)
#define rwlock_init(s) spin_lock_init(s)
#define __lkpi_lock(s) lkpi_sleeplock_lock(&(s)->l)
#define __lkpi_unlock(s) lkpi_sleeplock_unlock(&(s)->l)
#define spin_lock(s) __lkpi_lock(s)
#define spin_unlock(s) __lkpi_unlock(s)
#define spin_lock_nested(s, n) __lkpi_lock(s)
#define spin_lock_bh(s) __lkpi_lock(s)
#define spin_unlock_bh(s) __lkpi_unlock(s)
#define spin_lock_irq(s) __lkpi_lock(s)
#define spin_unlock_irq(s) __lkpi_unlock(s)
#define spin_lock_irqsave(s, f) do { (f) = 0; __lkpi_lock(s); } while (0)
#define spin_lock_irqsave_nested(s, f, n) spin_lock_irqsave(s, f)
#define spin_unlock_irqrestore(s, f) do { (void)(f); __lkpi_unlock(s); } while (0)
#define spin_trylock(s) lkpi_sleeplock_trylock(&(s)->l)
#define spin_trylock_irqsave(s, f) ({ (f) = 0; spin_trylock(s); })
#define spin_trylock_irq(s) spin_trylock(s)
#define spin_is_locked(s) lkpi_sleeplock_locked(&(s)->l)
#define assert_spin_locked(s) do { } while (0)
#define raw_spin_lock(s) __lkpi_lock(s)
#define raw_spin_unlock(s) __lkpi_unlock(s)
#define raw_spin_lock_irq(s) __lkpi_lock(s)
#define raw_spin_unlock_irq(s) __lkpi_unlock(s)
#define raw_spin_lock_irqsave(s, f) spin_lock_irqsave(s, f)
#define raw_spin_unlock_irqrestore(s, f) spin_unlock_irqrestore(s, f)
#define raw_spin_trylock(s) spin_trylock(s)
#define read_lock(s) __lkpi_lock(s)
#define read_unlock(s) __lkpi_unlock(s)
#define write_lock(s) __lkpi_lock(s)
#define write_unlock(s) __lkpi_unlock(s)
#define read_lock_irqsave(s, f) spin_lock_irqsave(s, f)
#define read_unlock_irqrestore(s, f) spin_unlock_irqrestore(s, f)
#define write_lock_irqsave(s, f) spin_lock_irqsave(s, f)
#define write_unlock_irqrestore(s, f) spin_unlock_irqrestore(s, f)
#define write_lock_irq(s) __lkpi_lock(s)
#define write_unlock_irq(s) __lkpi_unlock(s)
#define read_lock_irq(s) __lkpi_lock(s)
#define read_unlock_irq(s) __lkpi_unlock(s)
int _atomic_dec_and_lock(atomic_t *atomic, spinlock_t *lock);
#define atomic_dec_and_lock(a, l) _atomic_dec_and_lock(a, l)
#define atomic_dec_and_lock_irqsave(a, l, f) ({ (f) = 0; _atomic_dec_and_lock(a, l); })
DEFINE_LOCK_GUARD_1(spinlock, spinlock_t, spin_lock(_T->lock), spin_unlock(_T->lock))
DEFINE_LOCK_GUARD_1(spinlock_irq, spinlock_t, spin_lock_irq(_T->lock), spin_unlock_irq(_T->lock))
DEFINE_LOCK_GUARD_1(spinlock_irqsave, spinlock_t, spin_lock_irqsave(_T->lock, _T->flags),
	spin_unlock_irqrestore(_T->lock, _T->flags), unsigned long flags)
DEFINE_LOCK_GUARD_1(raw_spinlock, raw_spinlock_t, raw_spin_lock(_T->lock), raw_spin_unlock(_T->lock))
DEFINE_LOCK_GUARD_1(raw_spinlock_irqsave, raw_spinlock_t, raw_spin_lock_irqsave(_T->lock, _T->flags),
	raw_spin_unlock_irqrestore(_T->lock, _T->flags), unsigned long flags)
DEFINE_LOCK_GUARD_1(read_lock, rwlock_t, read_lock(_T->lock), read_unlock(_T->lock))
DEFINE_LOCK_GUARD_1(write_lock, rwlock_t, write_lock(_T->lock), write_unlock(_T->lock))
#endif
