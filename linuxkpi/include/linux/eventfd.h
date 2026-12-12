/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_EVENTFD_H
#define _LKPI_LINUX_EVENTFD_H
#include <linux/err.h>
struct eventfd_ctx;
static inline struct eventfd_ctx *eventfd_ctx_fdget(int fd) { return ERR_PTR(-ENOSYS); }
static inline void eventfd_ctx_put(struct eventfd_ctx *ctx) { }
static inline void eventfd_signal(struct eventfd_ctx *ctx) { }
#endif
