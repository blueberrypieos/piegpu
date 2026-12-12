/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_HRTIMER_TYPES_H
#define _LKPI_LINUX_HRTIMER_TYPES_H
#include <linux/types.h>
#include <linux/timer_types.h>
typedef int clockid_t;
#define CLOCK_REALTIME 0
#define CLOCK_MONOTONIC 1
#define CLOCK_MONOTONIC_RAW 4
#define CLOCK_BOOTTIME 7
enum hrtimer_restart {
	HRTIMER_NORESTART,
	HRTIMER_RESTART,
};
struct hrtimer {
	struct {
		ktime_t expires;
	} node;
	struct timer_list t;
	enum hrtimer_restart (*function)(struct hrtimer *);
	u8 state;
};
#endif
