/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_SCHED_MM_H
#define _LKPI_LINUX_SCHED_MM_H
#include <linux/sched.h>
#include <linux/gfp.h>
static inline unsigned int memalloc_noreclaim_save(void) { return 0; }
static inline void memalloc_noreclaim_restore(unsigned int flags) { }
static inline unsigned int memalloc_nofs_save(void) { return 0; }
static inline void memalloc_nofs_restore(unsigned int flags) { }
static inline unsigned int memalloc_noio_save(void) { return 0; }
static inline void memalloc_noio_restore(unsigned int flags) { }
#define might_alloc(gfp) do { } while (0)
#define mmgrab(mm) do { } while (0)
#define mmdrop(mm) do { } while (0)
#define mmget_not_zero(mm) 1
#define mmput(mm) do { } while (0)
#endif
