/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_LOCKDEP_H
#define _LKPI_LINUX_LOCKDEP_H
#include <linux/lockdep_types.h>
#define lockdep_assert_held(l) do { (void)(l); } while (0)
#define lockdep_assert_held_once(l) do { (void)(l); } while (0)
#define lockdep_assert_held_write(l) do { (void)(l); } while (0)
#define lockdep_assert_held_read(l) do { (void)(l); } while (0)
#define lockdep_assert_not_held(l) do { (void)(l); } while (0)
#define lockdep_assert_none_held_once() do { } while (0)
#define lockdep_assert(c) do { } while (0)
#define lockdep_assert_once(c) do { } while (0)
#define lockdep_assert_irqs_disabled() do { } while (0)
#define lockdep_assert_irqs_enabled() do { } while (0)
#define lockdep_assert_in_irq() do { } while (0)
#define lockdep_assert_preemption_disabled() do { } while (0)
#define lockdep_is_held(l) 1
#define lockdep_set_class(l, k) do { (void)(k); } while (0)
#define lockdep_set_class_and_name(l, k, n) do { (void)(k); } while (0)
#define lockdep_set_subclass(l, s) do { } while (0)
#define lockdep_init_map(m, n, k, s) do { (void)(k); } while (0)
#define lock_map_acquire(m) do { } while (0)
#define lock_map_release(m) do { } while (0)
#define lock_map_acquire_read(m) do { } while (0)
#define lock_map_acquire_try(m) do { } while (0)
#define might_lock(l) do { } while (0)
#define might_lock_nested(l, s) do { } while (0)
#define lockdep_off() do { } while (0)
#define lockdep_on() do { } while (0)
#define lock_acquire(...) do { } while (0)
#define lock_acquire_shared_recursive(...) do { } while (0)
#define lock_acquire_exclusive(...) do { } while (0)
#define lock_acquire_shared(...) do { } while (0)
#define lock_release(...) do { } while (0)
#define lockdep_pin_lock(l) ((struct pin_cookie){ })
#define lockdep_unpin_lock(l, c) do { } while (0)
#define lock_is_held(m) 1
#define debug_check_no_locks_held() do { } while (0)
#define STATIC_LOCKDEP_MAP_INIT(n, k) { }
#define fs_reclaim_acquire(gfp) do { } while (0)
#define fs_reclaim_release(gfp) do { } while (0)
#endif
