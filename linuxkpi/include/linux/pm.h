/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_PM_H
#define _LKPI_LINUX_PM_H
enum rpm_status { RPM_ACTIVE, RPM_RESUMING, RPM_SUSPENDED, RPM_SUSPENDING };
struct device;
struct dev_pm_ops {
	int (*suspend)(struct device *dev);
	int (*resume)(struct device *dev);
	int (*runtime_suspend)(struct device *dev);
	int (*runtime_resume)(struct device *dev);
};
struct dev_pm_domain {
	struct dev_pm_ops ops;
};

#define SET_SYSTEM_SLEEP_PM_OPS(s, r)
#define SYSTEM_SLEEP_PM_OPS(s, r)
#define RUNTIME_PM_OPS(s, r, i) .runtime_suspend = (s), .runtime_resume = (r),
#define SET_RUNTIME_PM_OPS(s, r, i) RUNTIME_PM_OPS(s, r, i)
#define DEFINE_SIMPLE_DEV_PM_OPS(name, s, r) const struct dev_pm_ops name = { }
#define DEFINE_RUNTIME_DEV_PM_OPS(name, s, r, i) static const struct dev_pm_ops name = { RUNTIME_PM_OPS(s, r, i) }
#define pm_sleep_ptr(p) NULL
#define pm_ptr(p) NULL
typedef struct pm_message { int event; } pm_message_t;
#endif
