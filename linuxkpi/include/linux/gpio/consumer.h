/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_GPIO_CONSUMER_H
#define _LKPI_LINUX_GPIO_CONSUMER_H

#include <linux/err.h>
struct device;
struct gpio_desc;
enum gpiod_flags {
	GPIOD_ASIS = 0,
	GPIOD_IN = 1,
	GPIOD_OUT_LOW = 3,
	GPIOD_OUT_HIGH = 7,
};
static inline struct gpio_desc *devm_gpiod_get_optional(struct device *dev, const char *con_id, enum gpiod_flags flags) { return NULL; }
static inline struct gpio_desc *gpiod_get_optional(struct device *dev, const char *con_id, enum gpiod_flags flags) { return NULL; }
static inline struct gpio_desc *devm_gpiod_get(struct device *dev, const char *con_id, enum gpiod_flags flags) { return ERR_PTR(-ENOENT); }
static inline int gpiod_get_value_cansleep(const struct gpio_desc *desc) { return 0; }
static inline int gpiod_get_value(const struct gpio_desc *desc) { return 0; }
static inline void gpiod_set_value_cansleep(struct gpio_desc *desc, int value) { }
static inline void gpiod_set_value(struct gpio_desc *desc, int value) { }
static inline int gpiod_to_irq(const struct gpio_desc *desc) { return -EINVAL; }
#endif
