/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_TIME64_H
#define _LKPI_LINUX_TIME64_H
#include <linux/types.h>
#include <linux/math64.h>
#include <vdso/time64.h>
struct timespec64 {
	time64_t tv_sec;
	long tv_nsec;
};
struct itimerspec64 {
	struct timespec64 it_interval;
	struct timespec64 it_value;
};
#define TIME64_MAX ((s64)~((u64)1 << 63))
#define TIME64_MIN (-TIME64_MAX - 1)
#define KTIME_MAX ((s64)~((u64)1 << 63))
#define KTIME_MIN (-KTIME_MAX - 1)
#define KTIME_SEC_MAX (KTIME_MAX / NSEC_PER_SEC)
static inline struct timespec64 ns_to_timespec64(s64 nsec)
{ struct timespec64 ts = { 0, 0 }; if (!nsec) return ts; ts.tv_sec = nsec / NSEC_PER_SEC; ts.tv_nsec = nsec % NSEC_PER_SEC;
  if (ts.tv_nsec < 0) { ts.tv_sec--; ts.tv_nsec += NSEC_PER_SEC; } return ts; }
static inline s64 timespec64_to_ns(const struct timespec64 *ts) { return ((s64)ts->tv_sec * NSEC_PER_SEC) + ts->tv_nsec; }
static inline bool timespec64_valid(const struct timespec64 *ts) { return ts->tv_sec >= 0 && (unsigned long)ts->tv_nsec < NSEC_PER_SEC; }
#endif
