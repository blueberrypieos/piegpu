/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_PM_DOMAIN_H
#define _LKPI_LINUX_PM_DOMAIN_H
#include <linux/device.h>
#include <linux/err.h>
static inline int of_count_phandle_stub(void) { return 0; }
/* Usage: the returned consumer reference is logical; PIEGfx owns the domain hardware. */
struct device *dev_pm_domain_attach_by_id(struct device *dev, unsigned int index);
void dev_pm_domain_detach(struct device *dev, bool power_off);
#endif
