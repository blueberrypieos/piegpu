/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_SCHED_STUBS_H
#define _LKPI_LINUX_SCHED_STUBS_H

#define might_sleep() do { } while (0)
#define might_sleep_if(c) do { } while (0)
#define might_fault() do { } while (0)
#define might_resched() do { } while (0)
#define cant_sleep() do { } while (0)
#define non_block_start() do { } while (0)
#define non_block_end() do { } while (0)
int lkpi_cond_resched(void);
#define cond_resched() lkpi_cond_resched()
#endif
