/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_MUTEX_TYPES_H
#define _LKPI_LINUX_MUTEX_TYPES_H
#include <lkpi/sleeplock.h>
struct mutex {
	struct lkpi_sleeplock l;
};
#endif
