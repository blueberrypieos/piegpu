/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_SEQLOCK_TYPES_H
#define _LKPI_LINUX_SEQLOCK_TYPES_H
#include <linux/spinlock_types.h>
typedef struct seqcount {
	unsigned sequence;
} seqcount_t;
typedef struct {
	seqcount_t seqcount;
	spinlock_t lock;
} seqlock_t;
typedef seqcount_t seqcount_spinlock_t;
typedef seqcount_t seqcount_mutex_t;
typedef seqcount_t seqcount_ww_mutex_t;
typedef seqcount_t seqcount_raw_spinlock_t;
#endif
