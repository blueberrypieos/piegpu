/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_CLK_H
#define _LKPI_LINUX_CLK_H

#include <linux/err.h>
#include <linux/types.h>
struct clk;
struct device;
struct device_node;
struct of_phandle_args;

struct clk *clk_get(struct device *dev, const char *id);
struct clk *clk_get_optional(struct device *dev, const char *id);
struct clk *devm_clk_get(struct device *dev, const char *id);
struct clk *devm_clk_get_optional(struct device *dev, const char *id);
struct clk *devm_clk_get_enabled(struct device *dev, const char *id);
struct clk *devm_clk_get_prepared(struct device *dev, const char *id);
struct clk *of_clk_get(struct device_node *np, int index);
struct clk *of_clk_get_by_name(struct device_node *np, const char *name);
void clk_put(struct clk *clk);
void devm_clk_put(struct device *dev, struct clk *clk);

int clk_prepare(struct clk *clk);
void clk_unprepare(struct clk *clk);
int clk_enable(struct clk *clk);
void clk_disable(struct clk *clk);
static inline int clk_prepare_enable(struct clk *clk)
{
	int ret = clk_prepare(clk);
	if (ret)
		return ret;
	ret = clk_enable(clk);
	if (ret)
		clk_unprepare(clk);
	return ret;
}
static inline void clk_disable_unprepare(struct clk *clk)
{
	clk_disable(clk);
	clk_unprepare(clk);
}
bool __clk_is_enabled(struct clk *clk);

unsigned long clk_get_rate(struct clk *clk);
int clk_set_rate(struct clk *clk, unsigned long rate);
long clk_round_rate(struct clk *clk, unsigned long rate);
int clk_set_min_rate(struct clk *clk, unsigned long rate);
int clk_set_max_rate(struct clk *clk, unsigned long rate);
int clk_set_rate_range(struct clk *clk, unsigned long min, unsigned long max);
static inline int clk_set_rate_exclusive(struct clk *clk, unsigned long rate) { return clk_set_rate(clk, rate); }
static inline void clk_rate_exclusive_put(struct clk *clk) { }
static inline int clk_rate_exclusive_get(struct clk *clk) { return 0; }
struct clk *clk_get_parent(struct clk *clk);
static inline int clk_set_parent(struct clk *clk, struct clk *parent) { return -EINVAL; }
static inline int clk_get_rate_range_stub(void) { return 0; }

struct clk_bulk_data {
	const char *id;
	struct clk *clk;
};
/* Usage: get every clock the device's node names. Returns their number. */
int devm_clk_bulk_get_all(struct device *dev, struct clk_bulk_data **clocks);
int clk_bulk_prepare_enable(int count, const struct clk_bulk_data *clocks);
void clk_bulk_disable_unprepare(int count, const struct clk_bulk_data *clocks);
#endif
