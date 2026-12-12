/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_DELAY_H
#define _LKPI_LINUX_DELAY_H
#include <linux/types.h>
void lkpi_udelay(unsigned long usecs);
void lkpi_msleep(unsigned int msecs);
unsigned long msleep_interruptible(unsigned int msecs);
void usleep_range_state(unsigned long min, unsigned long max, unsigned int state);
#define udelay(n) lkpi_udelay(n)
#define ndelay(n) lkpi_udelay(((n) + 999) / 1000)
#define mdelay(n) lkpi_udelay((unsigned long)(n) * 1000)
static inline void usleep_range(unsigned long min, unsigned long max) { usleep_range_state(min, max, 2); }
static inline void fsleep(unsigned long usecs) { usleep_range(usecs, usecs); }
static inline void ssleep(unsigned int seconds) { lkpi_msleep(seconds * 1000); }
#endif
