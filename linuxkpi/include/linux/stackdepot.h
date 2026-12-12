/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_STACKDEPOT_H
#define _LKPI_LINUX_STACKDEPOT_H
#include <linux/types.h>
typedef u32 depot_stack_handle_t;
static inline depot_stack_handle_t stack_depot_save(unsigned long *entries, unsigned int nr, gfp_t gfp) { return 0; }
static inline void stack_depot_init(void) { }
static inline unsigned int stack_depot_fetch(depot_stack_handle_t h, unsigned long **entries) { return 0; }
static inline int stack_depot_snprint(depot_stack_handle_t h, char *buf, size_t size, int spaces) { return 0; }
#endif
