/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_KMOD_H
#define _LKPI_LINUX_KMOD_H
#include <linux/errno.h>
static inline int request_module(const char *fmt, ...) { return -ENOSYS; }
#define request_module_nowait(...) (-ENOSYS)
#endif
