/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_RCUPDATE_H
#define _LKPI_LINUX_RCUPDATE_H

#include <linux/types.h>
#include <linux/compiler.h>
#include <linux/atomic.h>
#include <linux/cleanup.h>
#include <linux/bug.h>
#include <linux/rcupdate_wait.h>

void lkpi_rcu_read_lock(void);
void lkpi_rcu_read_unlock(void);
#define rcu_read_lock() lkpi_rcu_read_lock()
#define rcu_read_unlock() lkpi_rcu_read_unlock()
#define rcu_read_lock_bh() lkpi_rcu_read_lock()
#define rcu_read_unlock_bh() lkpi_rcu_read_unlock()
#define rcu_read_lock_sched() lkpi_rcu_read_lock()
#define rcu_read_unlock_sched() lkpi_rcu_read_unlock()
#define rcu_read_lock_held() 1
#define rcu_read_lock_any_held() 1
#define rcu_lockdep_assert(c, s) do { } while (0)
#define RCU_LOCKDEP_WARN(c, s) do { } while (0)
#define rcu_sleep_check() do { } while (0)
void synchronize_rcu(void);
#define synchronize_rcu_expedited() synchronize_rcu()
#define synchronize_rcu_tasks() synchronize_rcu()
void call_rcu(struct rcu_head *head, rcu_callback_t func);
void rcu_barrier(void);
#define call_rcu_hurry call_rcu

#define RCU_INITIALIZER(v) (typeof(*(v)) __force __rcu *)(v)
#define rcu_assign_pointer(p, v) do { smp_store_release(&(p), RCU_INITIALIZER(v)); } while (0)
#define RCU_INIT_POINTER(p, v) do { WRITE_ONCE(p, RCU_INITIALIZER(v)); } while (0)
#define rcu_replace_pointer(rcu_ptr, ptr, c) ({ \
	typeof(ptr) __tmp = rcu_dereference_protected((rcu_ptr), (c)); \
	rcu_assign_pointer((rcu_ptr), (ptr)); __tmp; })
#define rcu_access_pointer(p) ((typeof(*(p)) __force *)READ_ONCE(p))
#define rcu_dereference(p) ((typeof(*(p)) __force *)READ_ONCE(p))
#define rcu_dereference_check(p, c) rcu_dereference(p)
#define rcu_dereference_protected(p, c) ((typeof(*(p)) __force *)(p))
#define rcu_dereference_raw(p) rcu_dereference(p)
#define rcu_dereference_bh(p) rcu_dereference(p)
#define rcu_dereference_sched(p) rcu_dereference(p)
#define rcu_dereference_raw_check(p) rcu_dereference(p)
#define rcu_pointer_handoff(p) (p)
#define unrcu_pointer(p) ((typeof(*(p)) __force *)(p))

#define __kvfree_rcu_offset_ok(off) ((unsigned long)(off) < 4096)
#define kfree_rcu(ptr, rhf) do { typeof(ptr) ___p = (ptr); if (___p) \
	call_rcu(&___p->rhf, (rcu_callback_t)(unsigned long)offsetof(typeof(*___p), rhf)); } while (0)
#define kvfree_rcu(ptr, rhf) kfree_rcu(ptr, rhf)
void kvfree_call_rcu(struct rcu_head *head, void *ptr);
#define kfree_rcu_mightsleep(ptr) do { synchronize_rcu(); kfree(ptr); } while (0)
#define kvfree_rcu_mightsleep(ptr) kfree_rcu_mightsleep(ptr)
static inline void init_rcu_head(struct rcu_head *head) { }
static inline void destroy_rcu_head(struct rcu_head *head) { }
static inline void init_rcu_head_on_stack(struct rcu_head *head) { }
static inline void destroy_rcu_head_on_stack(struct rcu_head *head) { }
DEFINE_LOCK_GUARD_0(rcu, rcu_read_lock(), rcu_read_unlock())
#define rcu_head_init(h) do { } while (0)
#endif
