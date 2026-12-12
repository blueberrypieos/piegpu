/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_RTMUTEX_H
#define _LKPI_LINUX_RTMUTEX_H
#include <linux/mutex.h>
struct rt_mutex {
	struct mutex m;
};
#define rt_mutex_init(l) mutex_init(&(l)->m)
#define rt_mutex_lock(l) mutex_lock(&(l)->m)
#define rt_mutex_unlock(l) mutex_unlock(&(l)->m)
#define rt_mutex_trylock(l) mutex_trylock(&(l)->m)
#endif
