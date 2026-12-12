/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_OF_CLK_H
#define _LKPI_LINUX_OF_CLK_H
#include <linux/of.h>
static inline unsigned int of_clk_get_parent_count(const struct device_node *np) { return 0; }
#endif
