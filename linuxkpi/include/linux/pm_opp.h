/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_PM_OPP_H
#define _LKPI_LINUX_PM_OPP_H
#include <linux/types.h>
#include <linux/err.h>
struct device;
struct device_node;
struct icc_path;
/* Usage: devm_pm_opp_of_add_table reads the device's operating-points-v2 table.
 * Entries live as long as the device. The find functions return an entry that
 * dev_pm_opp_put gives back, or an error pointer. Setting an entry only
 * records it. The kernel and the GPU's management unit own rates and voltages. */
struct dev_pm_opp;
int devm_pm_opp_of_add_table(struct device *dev);
int devm_pm_opp_set_clkname(struct device *dev, const char *name);
int devm_pm_opp_set_supported_hw(struct device *dev, const u32 *versions, unsigned int count);
int dev_pm_opp_of_find_icc_paths(struct device *dev, void *table);
int dev_pm_opp_add(struct device *dev, unsigned long freq, unsigned long volt);
int dev_pm_opp_get_opp_count(struct device *dev);
struct dev_pm_opp *dev_pm_opp_find_freq_exact(struct device *dev, unsigned long freq, bool available);
struct dev_pm_opp *dev_pm_opp_find_freq_ceil(struct device *dev, unsigned long *freq);
struct dev_pm_opp *dev_pm_opp_find_freq_floor(struct device *dev, unsigned long *freq);
struct dev_pm_opp *dev_pm_opp_find_bw_ceil(struct device *dev, unsigned int *bw, int index);
unsigned long dev_pm_opp_get_freq(struct dev_pm_opp *opp);
unsigned int dev_pm_opp_get_level(struct dev_pm_opp *opp);
unsigned long dev_pm_opp_get_bw(struct dev_pm_opp *opp, bool peak, int index);
struct device_node *dev_pm_opp_get_of_node(struct dev_pm_opp *opp);
void dev_pm_opp_put(struct dev_pm_opp *opp);
int dev_pm_opp_set_opp(struct device *dev, struct dev_pm_opp *opp);
int dev_pm_opp_set_rate(struct device *dev, unsigned long freq);
#endif
