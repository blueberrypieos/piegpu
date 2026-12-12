/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_REGULATOR_CONSUMER_H
#define _LKPI_LINUX_REGULATOR_CONSUMER_H
#include <linux/err.h>
struct regulator;
struct device;
/* Usage: fixed supply metadata is read-only. Enable and disable never change hardware. */
struct regulator *regulator_get(struct device *dev, const char *id);
struct regulator *regulator_get_optional(struct device *dev, const char *id);
struct regulator *devm_regulator_get(struct device *dev, const char *id);
struct regulator *devm_regulator_get_optional(struct device *dev, const char *id);
void regulator_put(struct regulator *r);
int regulator_get_voltage(struct regulator *r);
int regulator_set_voltage(struct regulator *r, int min_uv, int max_uv);
static inline int regulator_enable(struct regulator *r) { return 0; }
static inline int regulator_disable(struct regulator *r) { return 0; }
static inline int regulator_is_enabled(struct regulator *r) { return 1; }
#endif
