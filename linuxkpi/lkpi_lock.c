/*
 * SPDX-License-Identifier: BSD-2-Clause
 * Copyright (c) 2026 The Blueberry Pie OS Authors
 */

#include <linux/kernel.h>
#include <linux/mutex.h>
#include <linux/spinlock.h>
#include <linux/rwsem.h>
#include <linux/ww_mutex.h>
#include <linux/refcount.h>
#include <linux/sched.h>
#include <lkpi/sleeplock.h>
#include <lkpi/darwin.h>

static inline unsigned long
lkpi_self(void)
{
	return (unsigned long)lkpi_darwin_current_thread();
}

bool
lkpi_sleeplock_trylock(struct lkpi_sleeplock *l)
{
	unsigned long z = 0;
	return __atomic_compare_exchange_n(&l->owner, &z, lkpi_self(), false,
	           __ATOMIC_ACQUIRE, __ATOMIC_RELAXED);
}

int
lkpi_sleeplock_lock_check(struct lkpi_sleeplock *l, int mode, int (*check)(void *), void *arg)
{
	unsigned long self = lkpi_self();
	for (;;) {
		unsigned long o = 0;
		if (__atomic_compare_exchange_n(&l->owner, &o, self, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED))
			return 0;
		if ((o & ~LKPI_SLEEPLOCK_WAITERS) == self)
			panic("piedrm: lock %p taken recursively", l);
		if (check) {
			int e = check(arg);
			if (e)
				return e;
		}
		if (!(o & LKPI_SLEEPLOCK_WAITERS) &&
		    !__atomic_compare_exchange_n(&l->owner, &o, o | LKPI_SLEEPLOCK_WAITERS, false,
		    __ATOMIC_RELAXED, __ATOMIC_RELAXED))
			continue;
		lkpi_darwin_prepare_wait(l, mode, 0);
		if (!(__atomic_load_n(&l->owner, __ATOMIC_ACQUIRE) & LKPI_SLEEPLOCK_WAITERS))
			lkpi_darwin_wakeup(l, 0);
		if (lkpi_darwin_block() == 2 && mode != LKPI_WAIT_UNINT) {
			lkpi_task_interrupted(mode);
			return -EINTR;
		}
	}
}

void
lkpi_sleeplock_lock(struct lkpi_sleeplock *l)
{
	if (!lkpi_sleeplock_trylock(l))
		lkpi_sleeplock_lock_check(l, LKPI_WAIT_UNINT, NULL, NULL);
}

int
lkpi_sleeplock_lock_interruptible(struct lkpi_sleeplock *l)
{
	if (lkpi_sleeplock_trylock(l))
		return 0;
	return lkpi_sleeplock_lock_check(l, LKPI_WAIT_SIGNAL, NULL, NULL);
}

int
lkpi_sleeplock_lock_killable(struct lkpi_sleeplock *l)
{
	if (lkpi_sleeplock_trylock(l))
		return 0;
	return lkpi_sleeplock_lock_check(l, LKPI_WAIT_KILLABLE, NULL, NULL);
}

void
lkpi_sleeplock_unlock(struct lkpi_sleeplock *l)
{
	unsigned long o = __atomic_exchange_n(&l->owner, 0, __ATOMIC_RELEASE);
	if ((o & ~LKPI_SLEEPLOCK_WAITERS) == 0)
		pr_err("unlock of %p, which was not locked\n", l);
	if (o & LKPI_SLEEPLOCK_WAITERS)
		lkpi_darwin_wakeup(l, 0);
}

bool
lkpi_sleeplock_owned(const struct lkpi_sleeplock *l)
{
	return (__atomic_load_n(&l->owner, __ATOMIC_RELAXED) & ~LKPI_SLEEPLOCK_WAITERS) == lkpi_self();
}

int
atomic_dec_and_mutex_lock(atomic_t *cnt, struct mutex *lock)
{
	if (atomic_add_unless(cnt, -1, 1))
		return 0;
	mutex_lock(lock);
	if (!atomic_dec_and_test(cnt)) {
		mutex_unlock(lock);
		return 0;
	}
	return 1;
}

int
_atomic_dec_and_lock(atomic_t *atomic, spinlock_t *lock)
{
	if (atomic_add_unless(atomic, -1, 1))
		return 0;
	spin_lock(lock);
	if (atomic_dec_and_test(atomic))
		return 1;
	spin_unlock(lock);
	return 0;
}

bool
refcount_dec_and_mutex_lock(refcount_t *r, struct mutex *lock)
{
	return atomic_dec_and_mutex_lock(&r->refs, lock);
}

bool
refcount_dec_and_lock(refcount_t *r, spinlock_t *lock)
{
	return _atomic_dec_and_lock(&r->refs, lock);
}

bool
refcount_dec_and_lock_irqsave(refcount_t *r, spinlock_t *lock, unsigned long *flags)
{
	*flags = 0;
	return _atomic_dec_and_lock(&r->refs, lock);
}

static DEFINE_SPINLOCK(lkpi_rwsem_lock);

static bool
rwsem_try(struct rw_semaphore *sem, bool write)
{
	bool ok = false;
	spin_lock(&lkpi_rwsem_lock);
	if (write ? sem->count == 0 : sem->count >= 0) {
		sem->count = write ? -1 : sem->count + 1;
		ok = true;
	} else {
		sem->waiters++;
	}
	if (!ok)
		lkpi_darwin_prepare_wait(sem, LKPI_WAIT_UNINT, 0);
	spin_unlock(&lkpi_rwsem_lock);
	return ok;
}

static void
rwsem_lock(struct rw_semaphore *sem, bool write)
{
	while (!rwsem_try(sem, write)) {
		lkpi_darwin_block();
		spin_lock(&lkpi_rwsem_lock);
		sem->waiters--;
		spin_unlock(&lkpi_rwsem_lock);
	}
}

static void
rwsem_unlock(struct rw_semaphore *sem, bool write)
{
	spin_lock(&lkpi_rwsem_lock);
	if (write)
		sem->count = 0;
	else
		sem->count--;
	bool wake = sem->waiters && sem->count == 0;
	spin_unlock(&lkpi_rwsem_lock);
	if (wake)
		lkpi_darwin_wakeup(sem, 0);
}

void down_read(struct rw_semaphore *sem) { rwsem_lock(sem, false); }
int down_read_interruptible(struct rw_semaphore *sem) { rwsem_lock(sem, false); return 0; }
int down_read_killable(struct rw_semaphore *sem) { rwsem_lock(sem, false); return 0; }
void up_read(struct rw_semaphore *sem) { rwsem_unlock(sem, false); }
void down_write(struct rw_semaphore *sem) { rwsem_lock(sem, true); }
int down_write_killable(struct rw_semaphore *sem) { rwsem_lock(sem, true); return 0; }
void up_write(struct rw_semaphore *sem) { rwsem_unlock(sem, true); }

int
down_read_trylock(struct rw_semaphore *sem)
{
	int ok = 0;
	spin_lock(&lkpi_rwsem_lock);
	if (sem->count >= 0) {
		sem->count++;
		ok = 1;
	}
	spin_unlock(&lkpi_rwsem_lock);
	return ok;
}

int
down_write_trylock(struct rw_semaphore *sem)
{
	int ok = 0;
	spin_lock(&lkpi_rwsem_lock);
	if (sem->count == 0) {
		sem->count = -1;
		ok = 1;
	}
	spin_unlock(&lkpi_rwsem_lock);
	return ok;
}

void
downgrade_write(struct rw_semaphore *sem)
{
	spin_lock(&lkpi_rwsem_lock);
	sem->count = 1;
	bool wake = sem->waiters != 0;
	spin_unlock(&lkpi_rwsem_lock);
	if (wake)
		lkpi_darwin_wakeup(sem, 0);
}

static int
ww_lock(struct ww_mutex *lock, struct ww_acquire_ctx *ctx, int mode, bool slow)
{
	for (;;) {
		mutex_lock(&lock->ctx_lock);
		if (ctx && lock->ctx == ctx) {
			mutex_unlock(&lock->ctx_lock);
			return -EALREADY;
		}
		if (lkpi_sleeplock_trylock(&lock->base.l)) {
			lock->ctx = ctx;
			if (ctx)
				ctx->acquired++;
			mutex_unlock(&lock->ctx_lock);
			return 0;
		}
		if (lkpi_sleeplock_owned(&lock->base.l))
			panic("pie-gpud: ww lock %p taken recursively", lock);
		struct ww_acquire_ctx *hold = lock->ctx;
		if (ctx && !slow && hold && ctx->acquired > 0 && hold->stamp < ctx->stamp) {
			mutex_unlock(&lock->ctx_lock);
			return -EDEADLK;
		}
		lkpi_darwin_prepare_wait(&lock->base.l, mode, 0);
		__atomic_fetch_or(&lock->base.l.owner, LKPI_SLEEPLOCK_WAITERS, __ATOMIC_RELAXED);
		mutex_unlock(&lock->ctx_lock);
		if (lkpi_darwin_block() == 2 && mode != LKPI_WAIT_UNINT) {
			lkpi_task_interrupted(mode);
			return -EINTR;
		}
	}
}

int ww_mutex_lock(struct ww_mutex *lock, struct ww_acquire_ctx *ctx) { return ww_lock(lock, ctx, LKPI_WAIT_UNINT, false); }
int ww_mutex_lock_interruptible(struct ww_mutex *lock, struct ww_acquire_ctx *ctx) { return ww_lock(lock, ctx, LKPI_WAIT_SIGNAL, false); }
void ww_mutex_lock_slow(struct ww_mutex *lock, struct ww_acquire_ctx *ctx) { ww_lock(lock, ctx, LKPI_WAIT_UNINT, true); }
int ww_mutex_lock_slow_interruptible(struct ww_mutex *lock, struct ww_acquire_ctx *ctx) { return ww_lock(lock, ctx, LKPI_WAIT_SIGNAL, true); }

int
ww_mutex_trylock(struct ww_mutex *lock, struct ww_acquire_ctx *ctx)
{
	if (!mutex_trylock(&lock->ctx_lock))
		return 0;
	int acquired = lkpi_sleeplock_trylock(&lock->base.l);
	if (acquired) {
		lock->ctx = ctx;
		if (ctx)
			ctx->acquired++;
	}
	mutex_unlock(&lock->ctx_lock);
	return acquired;
}

void
ww_mutex_unlock(struct ww_mutex *lock)
{
	mutex_lock(&lock->ctx_lock);
	struct ww_acquire_ctx *ctx = lock->ctx;
	if (ctx)
		ctx->acquired--;
	lock->ctx = NULL;
	lkpi_sleeplock_unlock(&lock->base.l);
	mutex_unlock(&lock->ctx_lock);
}
