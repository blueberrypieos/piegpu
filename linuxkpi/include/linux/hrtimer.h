/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_HRTIMER_H
#define _LKPI_LINUX_HRTIMER_H
#include <linux/hrtimer_types.h>
#include <linux/ktime.h>
#include <linux/timer.h>
enum hrtimer_mode {
	HRTIMER_MODE_ABS = 0x00,
	HRTIMER_MODE_REL = 0x01,
	HRTIMER_MODE_PINNED = 0x02,
	HRTIMER_MODE_SOFT = 0x04,
	HRTIMER_MODE_HARD = 0x08,
	HRTIMER_MODE_ABS_PINNED = 0x02,
	HRTIMER_MODE_REL_PINNED = 0x03,
	HRTIMER_MODE_ABS_SOFT = 0x04,
	HRTIMER_MODE_REL_SOFT = 0x05,
	HRTIMER_MODE_ABS_HARD = 0x08,
	HRTIMER_MODE_REL_HARD = 0x09,
};
void hrtimer_setup(struct hrtimer *timer, enum hrtimer_restart (*function)(struct hrtimer *),
    clockid_t clock_id, enum hrtimer_mode mode);
void hrtimer_init(struct hrtimer *timer, clockid_t which_clock, enum hrtimer_mode mode);
void hrtimer_start_range_ns(struct hrtimer *timer, ktime_t tim, u64 range_ns, const enum hrtimer_mode mode);
static inline void hrtimer_start(struct hrtimer *timer, ktime_t tim, const enum hrtimer_mode mode)
{ hrtimer_start_range_ns(timer, tim, 0, mode); }
int hrtimer_cancel(struct hrtimer *timer);
int hrtimer_try_to_cancel(struct hrtimer *timer);
bool hrtimer_active(const struct hrtimer *timer);
static inline bool hrtimer_is_queued(struct hrtimer *timer) { return hrtimer_active(timer); }
u64 hrtimer_forward(struct hrtimer *timer, ktime_t now, ktime_t interval);
static inline u64 hrtimer_forward_now(struct hrtimer *timer, ktime_t interval)
{ return hrtimer_forward(timer, ktime_get(), interval); }
static inline ktime_t hrtimer_get_expires(const struct hrtimer *timer) { return timer->node.expires; }
static inline void hrtimer_set_expires(struct hrtimer *timer, ktime_t time) { timer->node.expires = time; }
static inline s64 hrtimer_get_expires_ns(const struct hrtimer *timer) { return timer->node.expires; }
static inline ktime_t hrtimer_cb_get_time(struct hrtimer *timer) { return ktime_get(); }
static inline ktime_t hrtimer_expires_remaining(const struct hrtimer *timer) { return timer->node.expires - ktime_get(); }
static inline void hrtimer_add_expires_ns(struct hrtimer *timer, u64 ns) { timer->node.expires += ns; }
static inline void hrtimer_restart(struct hrtimer *timer) { hrtimer_start(timer, timer->node.expires, HRTIMER_MODE_ABS); }
struct hrtimer_sleeper {
	struct hrtimer timer;
	struct task_struct *task;
};
#endif
