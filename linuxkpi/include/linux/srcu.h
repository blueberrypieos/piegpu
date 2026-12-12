/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_SRCU_H
#define _LKPI_LINUX_SRCU_H
#include <linux/rcupdate.h>
struct srcu_struct { int dummy; };
#define DEFINE_SRCU(name) struct srcu_struct name
#define DEFINE_STATIC_SRCU(name) static struct srcu_struct name
static inline int init_srcu_struct(struct srcu_struct *ssp) { return 0; }
static inline void cleanup_srcu_struct(struct srcu_struct *ssp) { }
static inline int srcu_read_lock(struct srcu_struct *ssp) { rcu_read_lock(); return 0; }
static inline void srcu_read_unlock(struct srcu_struct *ssp, int idx) { rcu_read_unlock(); }
static inline void synchronize_srcu(struct srcu_struct *ssp) { synchronize_rcu(); }
#define srcu_dereference(p, ssp) rcu_dereference(p)
#endif
