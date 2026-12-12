/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_SCHED_CLOCK_H
#define _LKPI_LINUX_SCHED_CLOCK_H
#include <linux/types.h>
#include <linux/timekeeping.h>

static inline u64 sched_clock(void) { return ktime_get_ns(); }
static inline u64 running_clock(void) { return ktime_get_ns(); }
#endif
