/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_SEQLOCK_H
#define _LKPI_LINUX_SEQLOCK_H
#include <linux/compiler.h>
#include <linux/seqlock_types.h>
#include <linux/spinlock.h>
#include <linux/mutex.h>
#include <asm/processor.h>
#define SEQCNT_ZERO(name) { .sequence = 0 }
#define seqcount_init(s) do { (s)->sequence = 0; } while (0)
#define seqcount_spinlock_init(s, l) seqcount_init(s)
#define seqcount_mutex_init(s, l) seqcount_init(s)
#define seqcount_ww_mutex_init(s, l) seqcount_init(s)
static inline unsigned read_seqcount_begin(const seqcount_t *s)
{ unsigned r; while ((r = READ_ONCE(s->sequence)) & 1) cpu_relax(); smp_rmb(); return r; }
#define raw_read_seqcount_begin(s) read_seqcount_begin(s)
#define raw_read_seqcount(s) ({ unsigned __r = READ_ONCE((s)->sequence); smp_rmb(); __r; })
static inline int read_seqcount_retry(const seqcount_t *s, unsigned start)
{ smp_rmb(); return READ_ONCE(s->sequence) != start; }
#define __read_seqcount_retry(s, start) read_seqcount_retry(s, start)
static inline void write_seqcount_begin(seqcount_t *s) { WRITE_ONCE(s->sequence, s->sequence + 1); smp_wmb(); }
static inline void write_seqcount_end(seqcount_t *s) { smp_wmb(); WRITE_ONCE(s->sequence, s->sequence + 1); }
#define raw_write_seqcount_begin(s) write_seqcount_begin(s)
#define raw_write_seqcount_end(s) write_seqcount_end(s)
#define write_seqcount_invalidate(s) do { smp_wmb(); (s)->sequence += 2; } while (0)
#define __SEQLOCK_UNLOCKED(name) { }
#define DEFINE_SEQLOCK(x) seqlock_t x = __SEQLOCK_UNLOCKED(x)
#define seqlock_init(sl) do { seqcount_init(&(sl)->seqcount); spin_lock_init(&(sl)->lock); } while (0)
static inline unsigned read_seqbegin(const seqlock_t *sl) { return read_seqcount_begin(&sl->seqcount); }
static inline unsigned read_seqretry(const seqlock_t *sl, unsigned start) { return read_seqcount_retry(&sl->seqcount, start); }
static inline void write_seqlock(seqlock_t *sl) { spin_lock(&sl->lock); write_seqcount_begin(&sl->seqcount); }
static inline void write_sequnlock(seqlock_t *sl) { write_seqcount_end(&sl->seqcount); spin_unlock(&sl->lock); }
#define write_seqlock_irqsave(sl, f) do { (f) = 0; write_seqlock(sl); } while (0)
#define write_sequnlock_irqrestore(sl, f) do { (void)(f); write_sequnlock(sl); } while (0)
#define write_seqlock_irq(sl) write_seqlock(sl)
#define write_sequnlock_irq(sl) write_sequnlock(sl)
static inline void read_seqlock_excl(seqlock_t *sl) { spin_lock(&sl->lock); }
static inline void read_sequnlock_excl(seqlock_t *sl) { spin_unlock(&sl->lock); }
#endif
