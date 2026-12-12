/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_PROPERTY_H
#define _LKPI_LINUX_PROPERTY_H
#include <linux/types.h>
#include <linux/fwnode.h>
struct device;
static inline bool device_is_compatible_stub(void) { return false; }
#endif
