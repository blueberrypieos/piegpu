/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */

#ifndef _LKPI_LINUX_JIFFIES_H
#define _LKPI_LINUX_JIFFIES_H
#include <lkpi/config.h>
#include <linux/types.h>
#include <linux/math64.h>
#include <linux/time64.h>

#define HZ CONFIG_HZ
#if HZ != 1000
#error "LinuxKPI jiffy conversions require CONFIG_HZ=1000"
#endif
#define USER_HZ 100
#define MAX_JIFFY_OFFSET ((LONG_MAX >> 1) - 1)
#define NSEC_PER_JIFFY (NSEC_PER_SEC / HZ)
unsigned long lkpi_jiffies(void);
#define jiffies lkpi_jiffies()
#define jiffies_64 ((u64)lkpi_jiffies())
static inline u64 get_jiffies_64(void) { return lkpi_jiffies(); }
#define time_after(a, b) ((long)((b) - (a)) < 0)
#define time_before(a, b) time_after(b, a)
#define time_after_eq(a, b) ((long)((a) - (b)) >= 0)
#define time_before_eq(a, b) time_after_eq(b, a)
#define time_in_range(a, b, c) (time_after_eq(a, b) && time_before_eq(a, c))
#define time_is_before_jiffies(a) time_after(jiffies, a)
#define time_is_after_jiffies(a) time_before(jiffies, a)
#define time_is_before_eq_jiffies(a) time_after_eq(jiffies, a)
#define time_is_after_eq_jiffies(a) time_before_eq(jiffies, a)
#define time_after64(a, b) ((s64)((b) - (a)) < 0)
#define time_before64(a, b) time_after64(b, a)
static inline unsigned int jiffies_to_msecs(const unsigned long j) { return j; }
static inline unsigned int jiffies_to_usecs(const unsigned long j) { return j * 1000; }
static inline u64 jiffies_to_nsecs(const unsigned long j) { return (u64)j * NSEC_PER_MSEC; }
static inline u64 jiffies64_to_nsecs(u64 j) { return j * NSEC_PER_MSEC; }
static inline u64 jiffies64_to_msecs(u64 j) { return j; }
static inline unsigned long msecs_to_jiffies(const unsigned int m) { return m; }
static inline unsigned long usecs_to_jiffies(const unsigned int u) { return (u + 999) / 1000; }
static inline unsigned long nsecs_to_jiffies(u64 n) { return (n + NSEC_PER_MSEC - 1) / NSEC_PER_MSEC; }
static inline u64 nsecs_to_jiffies64(u64 n) { return nsecs_to_jiffies(n); }
static inline unsigned long timespec64_to_jiffies(const struct timespec64 *ts)
{ return ts->tv_sec * HZ + nsecs_to_jiffies(ts->tv_nsec); }
static inline clock_t jiffies_to_clock_t(unsigned long x) { return x / (HZ / USER_HZ); }
#define secs_to_jiffies(s) ((unsigned long)(s) * HZ)
#define round_jiffies_up(j) (j)
#define round_jiffies_up_relative(j) (j)
#define round_jiffies(j) (j)
#define round_jiffies_relative(j) (j)
static inline unsigned long jiffies_delta_to_msecs(long delta) { return delta > 0 ? delta : 0; }
#endif
