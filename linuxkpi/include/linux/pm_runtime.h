/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The Blueberry Pie OS Authors */
#ifndef _LKPI_LINUX_PM_RUNTIME_H
#define _LKPI_LINUX_PM_RUNTIME_H

#include <linux/device.h>
#include <linux/pm.h>
void pm_runtime_enable(struct device *dev);
void pm_runtime_disable(struct device *dev);
int devm_pm_runtime_enable(struct device *dev);
int pm_runtime_resume_and_get(struct device *dev);
int pm_runtime_get_sync(struct device *dev);
int pm_runtime_put_sync(struct device *dev);
int pm_runtime_get_if_in_use(struct device *dev);

int pm_runtime_get_if_active(struct device *dev);
int pm_runtime_suspend(struct device *dev);
int pm_runtime_force_suspend(struct device *dev);
int pm_runtime_force_resume(struct device *dev);
int lkpi_pm_runtime_poll(struct device *dev);
u64 lkpi_pm_runtime_due(struct device *dev, u64 now);
int pm_runtime_put_autosuspend(struct device *dev);
#define pm_runtime_put(dev) pm_runtime_put_autosuspend(dev)
#define pm_runtime_put_sync_suspend(dev) pm_runtime_put_sync(dev)
#define pm_runtime_put_noidle(dev) ((void)__atomic_sub_fetch(&(dev)->power.usage_count,1,__ATOMIC_ACQ_REL))
#define pm_runtime_get_noresume(dev) ((void)__atomic_add_fetch(&(dev)->power.usage_count,1,__ATOMIC_ACQ_REL))
static inline int pm_runtime_get(struct device *dev) { return pm_runtime_get_sync(dev); }
void pm_runtime_mark_last_busy(struct device *dev);
static inline void pm_runtime_use_autosuspend(struct device *dev) { dev->power.use_autosuspend=true; }
static inline void pm_runtime_dont_use_autosuspend(struct device *dev) { dev->power.use_autosuspend=false; }
static inline void pm_runtime_set_autosuspend_delay(struct device *dev, int delay) { dev->power.autosuspend_ms=delay>0?delay:0; }
static inline int pm_runtime_set_active(struct device *dev) { __atomic_store_n(&dev->power.runtime_status,RPM_ACTIVE,__ATOMIC_RELEASE); return 0; }
static inline void pm_runtime_set_suspended(struct device *dev) { __atomic_store_n(&dev->power.runtime_status,RPM_SUSPENDED,__ATOMIC_RELEASE); }
static inline bool pm_runtime_active(struct device *dev) { return __atomic_load_n(&dev->power.runtime_status,__ATOMIC_ACQUIRE)==RPM_ACTIVE || !dev->power.runtime_enabled; }
static inline bool pm_runtime_suspended(struct device *dev) { return __atomic_load_n(&dev->power.runtime_status,__ATOMIC_ACQUIRE)==RPM_SUSPENDED && dev->power.runtime_enabled; }
static inline bool pm_runtime_status_suspended(struct device *dev) { return __atomic_load_n(&dev->power.runtime_status,__ATOMIC_ACQUIRE)==RPM_SUSPENDED; }
static inline bool pm_runtime_enabled(struct device *dev) { return dev->power.runtime_enabled; }
static inline void pm_runtime_irq_safe(struct device *dev) { }
static inline void pm_runtime_no_callbacks(struct device *dev) { dev->power.no_callbacks = true; }
static inline int pm_runtime_resume(struct device *dev) { int r = pm_runtime_get_sync(dev); pm_runtime_put_noidle(dev); return r < 0 ? r : 0; }
#endif
