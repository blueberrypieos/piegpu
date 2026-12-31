/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_FAULT_INJECT_H
#define _LKPI_LINUX_FAULT_INJECT_H
#include <linux/types.h>
struct fault_attr { int unused; };
#define DECLARE_FAULT_ATTR(name) struct fault_attr name
static inline bool should_fail(struct fault_attr *attr, ssize_t size) { return false; }
#endif
