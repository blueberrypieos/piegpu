/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_PM_DOMAIN_H
#define _LKPI_LINUX_PM_DOMAIN_H
#include <linux/device.h>
#include <linux/err.h>
static inline int of_count_phandle_stub(void) { return 0; }
/* Usage: the returned consumer reference is logical; PIEGfx owns the domain hardware. */
struct device *dev_pm_domain_attach_by_id(struct device *dev, unsigned int index);
struct device *dev_pm_domain_attach_by_name(struct device *dev, const char *name);
struct notifier_block;
#define GENPD_NOTIFY_OFF 1
int dev_pm_genpd_add_notifier(struct device *dev, struct notifier_block *block);
int dev_pm_genpd_remove_notifier(struct device *dev);
static inline void dev_pm_genpd_synced_poweroff(struct device *dev) { }
void dev_pm_domain_detach(struct device *dev, bool power_off);
#endif
