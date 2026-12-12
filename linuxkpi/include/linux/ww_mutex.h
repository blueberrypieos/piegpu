/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_WW_MUTEX_H
#define _LKPI_LINUX_WW_MUTEX_H
#include <linux/mutex.h>
#include <linux/rcupdate.h>

struct ww_class {
	atomic_long_t stamp;
	unsigned int is_wait_die;
};
struct ww_acquire_ctx {
	unsigned long stamp;
	unsigned int acquired;
	struct ww_class *ww_class;
};
struct ww_mutex {
	struct mutex base;
	struct mutex ctx_lock;
	struct ww_acquire_ctx *ctx;
};
#define __WW_CLASS_INITIALIZER(ww_class, _is_wait_die) { .stamp = ATOMIC_LONG_INIT(0), .is_wait_die = _is_wait_die }
#define DEFINE_WD_CLASS(classname) struct ww_class classname = __WW_CLASS_INITIALIZER(classname, 1)
#define DEFINE_WW_CLASS(classname) struct ww_class classname = __WW_CLASS_INITIALIZER(classname, 0)
static inline void ww_mutex_init(struct ww_mutex *lock, struct ww_class *ww_class)
{ mutex_init(&lock->base); mutex_init(&lock->ctx_lock); lock->ctx = NULL; }
static inline void ww_acquire_init(struct ww_acquire_ctx *ctx, struct ww_class *ww_class)
{ ctx->stamp = atomic_long_inc_return(&ww_class->stamp); ctx->acquired = 0; ctx->ww_class = ww_class; }
static inline void ww_acquire_done(struct ww_acquire_ctx *ctx) { }
static inline void ww_acquire_fini(struct ww_acquire_ctx *ctx) { }
int ww_mutex_lock(struct ww_mutex *lock, struct ww_acquire_ctx *ctx);
int ww_mutex_lock_interruptible(struct ww_mutex *lock, struct ww_acquire_ctx *ctx);
void ww_mutex_lock_slow(struct ww_mutex *lock, struct ww_acquire_ctx *ctx);
int ww_mutex_lock_slow_interruptible(struct ww_mutex *lock, struct ww_acquire_ctx *ctx);
int ww_mutex_trylock(struct ww_mutex *lock, struct ww_acquire_ctx *ctx);
void ww_mutex_unlock(struct ww_mutex *lock);
static inline void ww_mutex_destroy(struct ww_mutex *lock) { }
static inline bool ww_mutex_is_locked(struct ww_mutex *lock) { return mutex_is_locked(&lock->base); }
#endif
