/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_CC_PLATFORM_H
#define _LKPI_LINUX_CC_PLATFORM_H
#include <linux/types.h>
enum cc_attr { CC_ATTR_MEM_ENCRYPT, CC_ATTR_HOST_MEM_ENCRYPT, CC_ATTR_GUEST_MEM_ENCRYPT };
static inline bool cc_platform_has(enum cc_attr attr) { return false; }
#endif
