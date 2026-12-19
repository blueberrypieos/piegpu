/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_RATELIMIT_TYPES_H
#define _LKPI_LINUX_RATELIMIT_TYPES_H
#define DEFAULT_RATELIMIT_INTERVAL	(5 * 100)
#define DEFAULT_RATELIMIT_BURST		10
struct lkpi_log_limit { unsigned long long next, dropped; };
static inline int lkpi_log_due(struct lkpi_log_limit *limit, unsigned long long now, unsigned long long *dropped)
{
	unsigned long long due = __atomic_load_n(&limit->next, __ATOMIC_RELAXED);
	if (now < due || !__atomic_compare_exchange_n(&limit->next, &due, now + 5000000000ULL,
	    0, __ATOMIC_RELAXED, __ATOMIC_RELAXED)) {
		__atomic_add_fetch(&limit->dropped, 1, __ATOMIC_RELAXED);
		return 0;
	}
	*dropped = __atomic_exchange_n(&limit->dropped, 0, __ATOMIC_RELAXED);
	return 1;
}
struct ratelimit_state {
	int interval, burst, printed, missed;
	unsigned long begin;
	unsigned long flags;
};
#define RATELIMIT_STATE_INIT(name, i, b) { .interval = (i), .burst = (b) }
#define DEFINE_RATELIMIT_STATE(name, i, b) struct ratelimit_state name = RATELIMIT_STATE_INIT(name, i, b)
#define __ratelimit(state) 1
static inline void ratelimit_state_init(struct ratelimit_state *rs, int interval, int burst)
{ rs->interval = interval; rs->burst = burst; }
static inline void ratelimit_set_flags(struct ratelimit_state *rs, unsigned long flags) { rs->flags = flags; }
#define RATELIMIT_MSG_ON_RELEASE 1
#endif
