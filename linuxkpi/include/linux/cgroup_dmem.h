/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_CGROUP_DMEM_H
#define _LKPI_LINUX_CGROUP_DMEM_H
#include <linux/types.h>
struct dmem_cgroup_region;
struct dmem_cgroup_pool_state;
static inline struct dmem_cgroup_region *dmem_cgroup_register_region(u64 size, const char *name_fmt, ...) { return NULL; }
static inline void dmem_cgroup_unregister_region(struct dmem_cgroup_region *region) { }
#endif
