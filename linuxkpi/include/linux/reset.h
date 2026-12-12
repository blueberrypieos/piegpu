/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_RESET_H
#define _LKPI_LINUX_RESET_H

#include <linux/err.h>
#include <linux/types.h>
struct device;
struct device_node;
struct reset_control;
int reset_control_reset(struct reset_control *rstc);
int reset_control_assert(struct reset_control *rstc);
int reset_control_deassert(struct reset_control *rstc);
int reset_control_status(struct reset_control *rstc);
void reset_control_put(struct reset_control *rstc);
struct reset_control *__reset_control_get(struct device *dev, const char *id, bool optional);
struct reset_control *__devm_reset_control_get(struct device *dev, const char *id, bool optional);
struct reset_control *of_reset_control_get(struct device_node *node, const char *id);
#define reset_control_get(dev, id) __reset_control_get(dev, id, false)
#define reset_control_get_exclusive(dev, id) __reset_control_get(dev, id, false)
#define reset_control_get_optional_exclusive(dev, id) __reset_control_get(dev, id, true)
#define devm_reset_control_get(dev, id) __devm_reset_control_get(dev, id, false)
#define devm_reset_control_get_exclusive(dev, id) __devm_reset_control_get(dev, id, false)
#define devm_reset_control_get_shared(dev, id) __devm_reset_control_get(dev, id, false)
#define devm_reset_control_get_optional(dev, id) __devm_reset_control_get(dev, id, true)
#define devm_reset_control_get_optional_exclusive(dev, id) __devm_reset_control_get(dev, id, true)
#define devm_reset_control_get_optional_shared(dev, id) __devm_reset_control_get(dev, id, true)
#endif
