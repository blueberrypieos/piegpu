/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_TIMEKEEPING_H
#define _LKPI_LINUX_TIMEKEEPING_H
#include <linux/ktime.h>

ktime_t ktime_get(void);
ktime_t ktime_get_real(void);
ktime_t ktime_get_raw(void);
#define ktime_get_boottime() ktime_get()
#define ktime_get_mono_fast_ns() ktime_get_ns()
#define ktime_get_raw_fast_ns() ktime_get_raw_ns()
#define ktime_get_boot_fast_ns() ktime_get_ns()
static inline u64 ktime_get_ns(void) { return ktime_get(); }
static inline u64 ktime_get_raw_ns(void) { return ktime_get_raw(); }
static inline u64 ktime_get_real_ns(void) { return ktime_get_real(); }
static inline u64 ktime_get_boottime_ns(void) { return ktime_get(); }
static inline time64_t ktime_get_seconds(void) { return ktime_get() / NSEC_PER_SEC; }
static inline time64_t ktime_get_real_seconds(void) { return ktime_get_real() / NSEC_PER_SEC; }
static inline void ktime_get_ts64(struct timespec64 *ts) { *ts = ns_to_timespec64(ktime_get()); }
static inline void ktime_get_real_ts64(struct timespec64 *ts) { *ts = ns_to_timespec64(ktime_get_real()); }
static inline ktime_t ktime_mono_to_real(ktime_t mono) { return mono + (ktime_get_real() - ktime_get()); }
static inline u64 local_clock(void) { return ktime_get_raw(); }
#endif
